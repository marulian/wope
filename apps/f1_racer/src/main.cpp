#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "f1_art.hpp"
#include "f1_components.hpp"
#include "f1_simulation.hpp"
#include "f1_systems.hpp"
#include "f1_tracks.hpp"
#include "f1_types.hpp"
#include "wope/wope.hpp"

namespace {

constexpr wope::Color kBgDark{12U, 14U, 18U, 255U};
constexpr wope::Color kPanelBg{18U, 22U, 30U, 255U};
constexpr wope::Color kPanelAlt{26U, 32U, 42U, 255U};
constexpr wope::Color kPanelBorder{64U, 74U, 90U, 255U};
constexpr wope::Color kF1Red{225U, 18U, 24U, 255U};
constexpr wope::Color kTextWhite{240U, 244U, 248U, 255U};
constexpr wope::Color kTextMuted{148U, 160U, 176U, 255U};
constexpr wope::Color kGold{250U, 206U, 52U, 255U};
constexpr wope::Color kSilver{198U, 208U, 218U, 255U};
constexpr wope::Color kBronze{212U, 138U, 76U, 255U};
constexpr wope::Color kPurple{216U, 98U, 255U, 255U};
constexpr wope::Color kGreen{68U, 226U, 118U, 255U};
constexpr wope::Color kCyan{54U, 216U, 242U, 255U};

using wope::ui::draw_centered_text;
using wope::ui::draw_panel;

}  // namespace

class F1RacerApp final : public wope::Application {
public:
    F1RacerApp()
        : wope::Application(wope::ApplicationConfig{
              .title = "WOPE - F1 Top-Down Racer (WASD Drive, Shift ERS, M Map, Tab Log, R Retry)",
              .width = f1_racer::kScreenWidth * f1_racer::kWindowScale,
              .height = f1_racer::kScreenHeight * f1_racer::kWindowScale,
              .logical_width = 0U,
              .logical_height = 0U,
              .integer_scale = false,
              .vsync = true,
              .resizable = true,
              .fixed_timestep = 1.0F / 60.0F,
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

protected:
    void on_init() override {
        world_canvas_ = renderer().create_render_target(
            f1_racer::kWorldCanvasWidth, f1_racer::kWorldCanvasHeight,
            wope::ScaleMode::PixelArt);
        hud_canvas_ = renderer().create_render_target(
            f1_racer::kScreenWidth, f1_racer::kHudHeight, wope::ScaleMode::PixelArt);
        ui_canvas_ = renderer().create_render_target(
            f1_racer::kScreenWidth, f1_racer::kScreenHeight, wope::ScaleMode::Nearest,
            wope::TextureAlphaMode::Cutout);
        screen_canvas_ = renderer().create_render_target(
            f1_racer::kDisplayWidth, f1_racer::kDisplayHeight, wope::ScaleMode::PixelArt);

        const auto now_steady = static_cast<wope::u64>(
            std::chrono::steady_clock::now().time_since_epoch().count());
        const auto now_sys = static_cast<wope::u64>(
            std::chrono::system_clock::now().time_since_epoch().count());
        weather_rng_ = wope::DeterministicRng{now_steady ^ (now_sys * 0x9E3779B97F4A7C15ULL) ^
                                              0xF1C4AE74ULL};
        online_.seed_match_rng((static_cast<wope::u64>(weather_rng_.next_u32()) << 32U) |
                               static_cast<wope::u64>(weather_rng_.next_u32()));

        (void)audio_.initialize();
        events().dispatcher().sink<f1_racer::SfxEvent>().connect<&F1RacerApp::on_sfx>(this);

        const auto car_rgba = f1_racer::build_car_sheet_rgba();
        car_sheet_tex_ = renderer().create_texture_rgba(
            f1_racer::kCarSheetWidth, f1_racer::kCarSheetHeight, car_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto cloud_rgba = f1_racer::build_cloud_shadow_rgba();
        cloud_shadow_tex_ = renderer().create_texture_rgba(
            f1_racer::kCloudShadowWidth, f1_racer::kCloudShadowHeight, cloud_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        auto& world = scene_.world();
        auto& reg = world.registry();

        state_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(state_entity_, "RaceState");
        reg.emplace<f1_racer::RaceStateComponent>(state_entity_);

        camera_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(camera_entity_, "MainCamera");
        reg.emplace<wope::components::TransformComponent>(camera_entity_);
        reg.emplace<wope::components::CameraComponent>(
            camera_entity_, wope::components::CameraComponent{
                                .zoom = f1_racer::kDefaultCameraZoom,
                                .min_zoom = f1_racer::kMinCameraZoom,
                                .max_zoom = f1_racer::kMaxCameraZoom,
                                .is_primary = true,
                            });
        reg.emplace<wope::components::CameraFollow2DComponent>(
            camera_entity_, wope::components::CameraFollow2DComponent{
                                .target = entt::null,
                                .target_center_offset = {0.0F, 0.0F},
                                .viewport_size = {static_cast<wope::f32>(f1_racer::kScreenWidth),
                                                  static_cast<wope::f32>(f1_racer::kPlayfieldHeight)},
                                .world_bounds = {0.0F, 0.0F,
                                                 static_cast<wope::f32>(f1_racer::kTrackWidth),
                                                 static_cast<wope::f32>(f1_racer::kTrackHeight)},
                                .follow_smoothing = 8.5F,
                                .look_smoothing = 6.0F,
                                .clamp_to_bounds = true,
                                .snap_next_frame = true,
                                .active = true,
                            });

        const wope::Vec2 vp{static_cast<wope::f32>(f1_racer::kScreenWidth),
                            static_cast<wope::f32>(f1_racer::kPlayfieldHeight)};

        // Gameplay runs deterministically via F1Simulation::advance_tick() in on_fixed_update().
        visual_system_ = &world.add_system<f1_racer::CarVisualSyncSystem>(
            wope::ecs::SystemPhase::Update, state_entity_, camera_entity_);
        world.add_system<wope::systems::Camera2DSystem>(wope::ecs::SystemPhase::Update);

        auto& render_sys = world.add_system<wope::systems::RenderSystem>(
            wope::ecs::SystemPhase::Render, renderer(), vp, f1_racer::kWorldArtScaleF);
        overlay_system_ = &world.add_system<f1_racer::TrackOverlayRenderSystem>(
            wope::ecs::SystemPhase::Render, renderer(), vp, &track_, state_entity_);
        overlay_system_->set_cloud_shadow_texture(cloud_shadow_tex_);
        render_sys.set_overlay_after_layer(
            -1, [this](entt::registry& reg, const wope::components::WorldCanvasFrame& frame) {
                if (overlay_system_ != nullptr) {
                    overlay_system_->render_ground(reg, frame);
                }
            });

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
                wope::Log::write(wope::LogLevel::Info, "F1Net",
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

    void on_fixed_update(wope::f32 fixed_dt) override {
        auto& reg = scene_.world().registry();
        auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);

        if (online_.is_in_game() && state.is_multiplayer) {
            if (state.phase == f1_racer::RacePhase::GridCountdown ||
                state.phase == f1_racer::RacePhase::Racing ||
                state.phase == f1_racer::RacePhase::CheckeredFlag ||
                state.phase == f1_racer::RacePhase::Results) {
                const wope::PlayerInputFrame local_frame =
                    f1_racer::sample_local_f1_input(input());
                (void)online_.fixed_step(local_frame, fixed_dt);
                if (state.phase != f1_racer::RacePhase::Results) {
                    scene_.world().run_phase(wope::ecs::SystemPhase::Update, fixed_dt);
                    f1_sim_.decay_visual_timers(fixed_dt);
                }
            }
            return;
        }

        if (state.phase == f1_racer::RacePhase::GridCountdown ||
            state.phase == f1_racer::RacePhase::Racing ||
            state.phase == f1_racer::RacePhase::CheckeredFlag) {
            const wope::PlayerInputFrame local_frame =
                f1_racer::sample_local_f1_input(input());
            f1_sim_.advance_tick(
                sp_tick_++, std::span<const wope::PlayerInputFrame>(&local_frame, 1U));
            scene_.world().run_phase(wope::ecs::SystemPhase::Update, fixed_dt);
            f1_sim_.decay_visual_timers(fixed_dt);
        }
    }

    void on_update(wope::f32 dt) override {
        if (flash_timer_ > 0.0F) {
            flash_timer_ = std::max(0.0F, flash_timer_ - dt);
        }
        if (lightning_flash_timer_ > 0.0F) {
            lightning_flash_timer_ = std::max(0.0F, lightning_flash_timer_ - dt);
        }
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

        if (track_tex_dirty_) {
            track_tex_debounce_ -= dt;
            if (track_tex_debounce_ <= 0.0F) {
                rebuild_track_texture(state.weather);
            }
        }

        // Global toggles.
        if (input().is_key_pressed(wope::KeyCode::M)) {
            state.show_minimap = !state.show_minimap;
            events().enqueue<f1_racer::SfxEvent>(
                f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
        }
        if (input().is_key_pressed(wope::KeyCode::B) ||
            input().is_key_pressed(wope::KeyCode::F1)) {
            state.show_debug = !state.show_debug;
        }
        if (input().is_key_pressed(wope::KeyCode::K)) {
            state.muted = !state.muted;
            audio_.set_muted(state.muted);
        }

        // Camera zoom (+ / - / 0 / scroll wheel).
        handle_zoom_input(reg);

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
                            0xF1C40000ULL;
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
            return;
        }

        // Record completed Cup GP race points automatically on arrival at Results.
        if (!state.is_multiplayer && state.phase == f1_racer::RacePhase::Results &&
            cup_state_.active && !cup_state_.race_recorded) {
            record_current_cup_race(reg, state);
        }

        // Quick circuit selection keys 1/2/3/4 within the active cup (disabled during active Cup GP).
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
                load_circuit(f1_racer::circuit_for_cup_slot(prev_cup, cup_mode_selected_ ? 0U : cur_slot),
                             f1_racer::RacePhase::CircuitSelect);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                return;
            }
            if (input().is_key_pressed(wope::KeyCode::Down) ||
                input().is_key_pressed(wope::KeyCode::S) ||
                input().is_key_pressed(wope::KeyCode::E) ||
                input().is_key_pressed(wope::KeyCode::Tab)) {
                const auto next_cup = static_cast<f1_racer::CupId>(
                    (static_cast<wope::u32>(cur_cup) + 1U) % f1_racer::kCupCount);
                load_circuit(f1_racer::circuit_for_cup_slot(next_cup, cup_mode_selected_ ? 0U : cur_slot),
                             f1_racer::RacePhase::CircuitSelect);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                return;
            }
            if (input().is_key_pressed(wope::KeyCode::Left) ||
                input().is_key_pressed(wope::KeyCode::A)) {
                const wope::u32 next_id =
                    (static_cast<wope::u32>(state.circuit_id) +
                     static_cast<wope::u32>(f1_racer::CircuitId::Count) - 1U) %
                    static_cast<wope::u32>(f1_racer::CircuitId::Count);
                load_circuit(static_cast<f1_racer::CircuitId>(next_id),
                             f1_racer::RacePhase::CircuitSelect);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                return;
            }
            if (input().is_key_pressed(wope::KeyCode::Right) ||
                input().is_key_pressed(wope::KeyCode::D)) {
                const wope::u32 next_id =
                    (static_cast<wope::u32>(state.circuit_id) + 1U) %
                    static_cast<wope::u32>(f1_racer::CircuitId::Count);
                load_circuit(static_cast<f1_racer::CircuitId>(next_id),
                             f1_racer::RacePhase::CircuitSelect);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                return;
            }
            if (input().is_key_pressed(wope::KeyCode::C)) {
                cup_mode_selected_ = !cup_mode_selected_;
                if (cup_mode_selected_ && cur_slot != 0U) {
                    load_circuit(f1_racer::circuit_for_cup_slot(cur_cup, 0U),
                                 f1_racer::RacePhase::CircuitSelect);
                }
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                return;
            }
            if (action_pressed) {
                if (cup_mode_selected_) {
                    start_cup_championship(cur_cup);
                } else {
                    cup_state_.reset();
                    load_circuit(state.circuit_id, f1_racer::RacePhase::GridCountdown);
                }
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            }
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
                const wope::u32 next_tab =
                    tab_next ? ((cur_tab + 1U) % tab_count)
                             : ((cur_tab + tab_count - 1U) % tab_count);
                state.results_tab = static_cast<f1_racer::ResultsTab>(next_tab);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            } else if (state.is_multiplayer) {
                if (input().is_key_pressed(wope::KeyCode::R)) {
                    online_.leave_room();
                } else if (online_.is_host() &&
                           (confirm_pressed || input().is_key_pressed(wope::KeyCode::Space))) {
                    (void)online_.return_to_lobby();
                } else if (!online_.is_host() &&
                           (confirm_pressed || input().is_key_pressed(wope::KeyCode::Space))) {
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
            } else if (confirm_pressed || input().is_key_pressed(wope::KeyCode::Space)) {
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
            return;
        }

        if (!state.is_multiplayer &&
            (input().is_key_pressed(wope::KeyCode::R) ||
             input().is_gamepad_pressed(0U, wope::GamepadButton::Back))) {
            load_circuit(state.circuit_id, f1_racer::RacePhase::GridCountdown);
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
            return;
        }

        if (!state.is_multiplayer && state.phase == f1_racer::RacePhase::Paused &&
            input().is_key_pressed(wope::KeyCode::C)) {
            cup_state_.reset();
            load_circuit(state.circuit_id, f1_racer::RacePhase::CircuitSelect);
            events().enqueue<f1_racer::SfxEvent>(
                f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            return;
        }

        if (!state.is_multiplayer &&
            (state.phase == f1_racer::RacePhase::Racing ||
             state.phase == f1_racer::RacePhase::Paused) &&
            (input().is_key_pressed(wope::KeyCode::P) || confirm_pressed)) {
            state.phase = (state.phase == f1_racer::RacePhase::Paused)
                              ? f1_racer::RacePhase::Racing
                              : f1_racer::RacePhase::Paused;
            sync_weather_ambience(state);
            events().enqueue<f1_racer::SfxEvent>(
                f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            return;
        }

        // Occasional distant thunder during active rain races (continuous rain/wind bed runs in AudioDevice).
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
            // Subtle engine hum pulse tied to player speed & throttle.
            engine_sfx_timer_ -= dt;
            if (engine_sfx_timer_ <= 0.0F && player_entity_ != entt::null &&
                reg.valid(player_entity_)) {
                const auto& p_in = reg.get<f1_racer::CarInputComponent>(player_entity_);
                const auto& p_ph = reg.get<f1_racer::CarPhysicsComponent>(player_entity_);
                if (p_in.throttle > 0.15F || p_in.ers || std::abs(p_ph.forward_speed) > 20.0F) {
                    const wope::f32 ratio =
                        std::clamp(std::abs(p_ph.forward_speed) / 185.0F, 0.0F, 1.15F);
                    events().enqueue<f1_racer::SfxEvent>(
                        f1_racer::SfxEvent{.id = f1_racer::SfxId::EnginePulse,
                                           .pitch_hint = 0.70F + ratio * 1.15F +
                                                         (p_ph.ers_active ? 0.20F : 0.0F)});
                    engine_sfx_timer_ = 0.085F;
                } else {
                    engine_sfx_timer_ = 0.12F;
                }
            }
        }
    }

    void on_render() override {
        auto& reg = scene_.world().registry();
        const auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);
        const auto cam = wope::components::resolve_primary_camera(reg);
        const auto frame = wope::components::compute_world_canvas_frame(
            cam.position * f1_racer::kWorldArtScaleF,
            wope::Vec2{static_cast<wope::f32>(f1_racer::kDisplayWidth),
                       static_cast<wope::f32>(f1_racer::kDisplayPlayfieldHeight)},
            cam.zoom);

        // Pass 1: Render 2x track (-100) -> ground overlays -> 48x48 cars (0) -> overhead overlays.
        renderer().set_render_target(world_canvas_);
        renderer().clear(f1_racer::weather_clear_color(track_.palette, state.weather));
        scene_.world().run_phase(wope::ecs::SystemPhase::Render, 0.0F);

        // Pass 2: Render 320x20 F1 broadcast telemetry top bar.
        renderer().set_render_target(hud_canvas_);
        render_hud(reg, state);

        // Pass 3: Render 320x240 cutout UI overlays & modal panels (alpha 0 or 255 only).
        renderer().set_render_target(ui_canvas_);
        renderer().clear({0U, 0U, 0U, 0U});

        if (state.phase == f1_racer::RacePhase::Racing ||
            state.phase == f1_racer::RacePhase::GridCountdown ||
            state.phase == f1_racer::RacePhase::CheckeredFlag) {
            render_weather_badge(state);
            if (state.show_minimap) {
                render_minimap(reg);
            }
            if (state.show_lap_feed && !state.lap_log.empty()) {
                render_lap_feed(state);
            }
            if (state.player_banner_timer > 0.0F && !state.player_banner_text.empty()) {
                render_player_banner(state);
            }
            if (state.is_multiplayer && online_.is_in_game()) {
                render_net_telemetry(state);
            }
            if (state.phase == f1_racer::RacePhase::Racing && player_entity_ != entt::null &&
                reg.valid(player_entity_) &&
                reg.get<f1_racer::CarPhysicsComponent>(player_entity_).wrong_way) {
                draw_panel(renderer(), {112.0F, 48.0F, 96.0F, 18.0F}, {42U, 10U, 12U, 255U},
                           kF1Red);
                draw_centered_text(renderer(), 160.0F, 52.0F, "WRONG WAY!", kGold, 2);
            }
        }

        if (state.phase == f1_racer::RacePhase::CircuitSelect) {
            render_circuit_select(state);
        } else if (state.phase == f1_racer::RacePhase::MultiplayerLobby) {
            render_multiplayer_lobby(state);
        } else if (state.phase == f1_racer::RacePhase::GridCountdown) {
            render_start_lights(state.lights_lit, false);
            render_weather_forecast(state);
        } else if (f1_sim_.go_flash_remaining() > 0.0F &&
                   state.phase == f1_racer::RacePhase::Racing) {
            render_start_lights(0U, true);
        } else if (state.phase == f1_racer::RacePhase::Paused) {
            render_paused_overlay(state);
        } else if (state.phase == f1_racer::RacePhase::CheckeredFlag) {
            draw_panel(renderer(), {76.0F, 92.0F, 168.0F, 36.0F}, kPanelBg, kGold);
            draw_centered_text(renderer(), 160.0F, 100.0F, "CHECKERED FLAG!", kGold, 2);
            draw_centered_text(renderer(), 160.0F, 117.0F, "FINALIZING STANDINGS...", kTextWhite,
                               1);
        } else if (state.phase == f1_racer::RacePhase::Results) {
            render_results_screen(reg, state);
        }

        // Pass 4: Composite 640x440 world + high-res weather FX + 2x HUD & cutout UI onto 640x480.
        renderer().set_render_target(screen_canvas_);
        renderer().clear(kBgDark);
        const wope::RectF playfield_rect{0.0F, static_cast<wope::f32>(f1_racer::kDisplayHudHeight),
                                         static_cast<wope::f32>(f1_racer::kDisplayWidth),
                                         static_cast<wope::f32>(f1_racer::kDisplayPlayfieldHeight)};
        renderer().draw_texture(world_canvas_, frame.canvas_src, playfield_rect);

        // Cutout-safe screen-space weather cues at crisp 640x440 resolution.
        render_weather_screen_fx(state, playfield_rect);

        // Cutout-safe impact flash (brief warm-white pop + amber/red screen-edge blast border).
        if (flash_timer_ > 0.095F) {
            renderer().draw_rect_filled(playfield_rect, {255U, 248U, 212U, 255U});
        } else if (flash_timer_ > 0.0F) {
            const wope::Color border_col = flash_timer_ > 0.05F
                                               ? wope::Color{255U, 152U, 36U, 255U}
                                               : wope::Color{220U, 42U, 22U, 255U};
            const wope::f32 thick =
                (flash_timer_ > 0.05F ? 4.0F : 2.0F) * f1_racer::kWorldArtScaleF;
            wope::ui::draw_border_flash(renderer(), playfield_rect, thick, border_col);
        }

        renderer().draw_texture(
            hud_canvas_,
            {0.0F, 0.0F, static_cast<wope::f32>(f1_racer::kScreenWidth),
             static_cast<wope::f32>(f1_racer::kHudHeight)},
            {0.0F, 0.0F, static_cast<wope::f32>(f1_racer::kDisplayWidth),
             static_cast<wope::f32>(f1_racer::kDisplayHudHeight)});
        renderer().draw_texture(
            ui_canvas_,
            {0.0F, 0.0F, static_cast<wope::f32>(f1_racer::kScreenWidth),
             static_cast<wope::f32>(f1_racer::kScreenHeight)},
            {0.0F, 0.0F, static_cast<wope::f32>(f1_racer::kDisplayWidth),
             static_cast<wope::f32>(f1_racer::kDisplayHeight)});

        // Pass 5: Present letterboxed 640x480 native canvas to window.
        renderer().set_render_target({});
        renderer().clear(kBgDark);
        const wope::RectF dst = wope::compute_letterboxed_frame(
            renderer().output_size(),
            {static_cast<wope::f32>(f1_racer::kDisplayWidth),
             static_cast<wope::f32>(f1_racer::kDisplayHeight)},
            false);
        renderer().draw_texture(
            screen_canvas_,
            {0.0F, 0.0F, static_cast<wope::f32>(f1_racer::kDisplayWidth),
             static_cast<wope::f32>(f1_racer::kDisplayHeight)},
            dst);
    }

    void on_shutdown() override {
        online_.shutdown();
        events().dispatcher().sink<f1_racer::SfxEvent>().disconnect(this);
        active_ambient_mode_ = AmbientWeatherMode::Silent;
        audio_.shutdown();
        scene_.on_unload();
        renderer().destroy_texture(track_tex_);
        renderer().destroy_texture(car_sheet_tex_);
        renderer().destroy_texture(cloud_shadow_tex_);
        renderer().destroy_texture(world_canvas_);
        renderer().destroy_texture(hud_canvas_);
        renderer().destroy_texture(ui_canvas_);
        renderer().destroy_texture(screen_canvas_);
        track_tex_ = {};
        car_sheet_tex_ = {};
        cloud_shadow_tex_ = {};
        world_canvas_ = {};
        hud_canvas_ = {};
        ui_canvas_ = {};
        screen_canvas_ = {};
    }

private:
    enum class AmbientWeatherMode : wope::u8 {
        Silent = 0,
        Cloudy = 1,
        Rain = 2
    };

    void sync_weather_ambience(const f1_racer::RaceStateComponent& state) {
        AmbientWeatherMode desired = AmbientWeatherMode::Silent;
        if (state.phase == f1_racer::RacePhase::GridCountdown ||
            state.phase == f1_racer::RacePhase::Racing ||
            state.phase == f1_racer::RacePhase::CheckeredFlag) {
            if (state.weather == f1_racer::WeatherType::Rain) {
                desired = AmbientWeatherMode::Rain;
            } else if (state.weather == f1_racer::WeatherType::Cloudy) {
                desired = AmbientWeatherMode::Cloudy;
            }
        }
        if (desired == active_ambient_mode_) {
            return;
        }
        active_ambient_mode_ = desired;
        switch (desired) {
            case AmbientWeatherMode::Rain:
                audio_.set_ambient_noise(wope::AmbientNoiseParams{
                    .volume = 0.095F,
                    .lowpass_hz = 2250.0F,
                    .highpass_hz = 380.0F,
                    .modulation_hz = 0.16F,
                    .modulation_depth = 0.15F,
                    .droplet_rate = 0.45F,
                });
                break;
            case AmbientWeatherMode::Cloudy:
                audio_.set_ambient_noise(wope::AmbientNoiseParams{
                    .volume = 0.040F,
                    .lowpass_hz = 560.0F,
                    .highpass_hz = 160.0F,
                    .modulation_hz = 0.12F,
                    .modulation_depth = 0.28F,
                    .droplet_rate = 0.0F,
                });
                break;
            case AmbientWeatherMode::Silent:
                audio_.set_ambient_noise(wope::AmbientNoiseParams{.volume = 0.0F});
                break;
        }
    }
    void handle_zoom_input(entt::registry& reg) {
        if (!reg.valid(camera_entity_)) {
            return;
        }
        auto& cam = reg.get<wope::components::CameraComponent>(camera_entity_);
        if (input().is_key_pressed(wope::KeyCode::Equals) ||
            input().is_key_pressed(wope::KeyCode::KpPlus)) {
            cam.zoom = std::clamp(cam.zoom + 0.125F, f1_racer::kMinCameraZoom,
                                  f1_racer::kMaxCameraZoom);
        } else if (input().is_key_pressed(wope::KeyCode::Minus) ||
                   input().is_key_pressed(wope::KeyCode::KpMinus)) {
            cam.zoom = std::clamp(cam.zoom - 0.125F, f1_racer::kMinCameraZoom,
                                  f1_racer::kMaxCameraZoom);
        } else if (input().is_key_pressed(wope::KeyCode::Num0)) {
            cam.zoom = f1_racer::kDefaultCameraZoom;
        }
        const wope::f32 scroll = input().scroll_delta();
        if (std::abs(scroll) > 0.01F) {
            cam.zoom = std::clamp(cam.zoom + scroll * 0.08F, f1_racer::kMinCameraZoom,
                                  f1_racer::kMaxCameraZoom);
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
                wope::f32 audio_gain = 1.0F;
                if (event.has_pos) {
                    const auto cam =
                        wope::components::resolve_primary_camera(scene_.world().registry());
                    const wope::Vec2 cam_center =
                        cam.position +
                        wope::Vec2{static_cast<wope::f32>(f1_racer::kScreenWidth) * 0.5F,
                                   static_cast<wope::f32>(f1_racer::kPlayfieldHeight) * 0.5F};
                    atten = wope::compute_distance_attenuation(event.world_pos, cam_center,
                                                               56.0F, 280.0F, 0.0F);
                    audio_gain = wope::compute_distance_attenuation(event.world_pos, cam_center,
                                                                    0.0F, 460.0F, 0.15F);
                }

                if (atten > 0.05F) {
                    wope::components::trigger_camera_shake(scene_.world().registry(),
                                                           0.72F * atten, 6.5F * atten);
                }
                if (atten >= 0.75F) {
                    flash_timer_ = std::max(flash_timer_, 0.135F);
                } else if (atten >= 0.35F) {
                    // Mid-distance blasts show only the edge border (below 0.095F whiteout).
                    flash_timer_ = std::max(flash_timer_, 0.085F);
                }

                // 4 balanced voices (sum <= 0.90 to avoid clipping and leave 4/8 voices free).
                audio_.play_tone({.freq_start_hz = 240.0F,
                                  .freq_end_hz = 26.0F,
                                  .duration_sec = 0.58F,
                                  .volume = 0.28F * audio_gain,
                                  .waveform = SynthWaveform::Noise});
                audio_.play_tone({.freq_start_hz = 108.0F,
                                  .freq_end_hz = 22.0F,
                                  .duration_sec = 0.54F,
                                  .volume = 0.24F * audio_gain,
                                  .waveform = SynthWaveform::Square,
                                  .delay_sec = 0.02F});
                audio_.play_tone({.freq_start_hz = 175.0F,
                                  .freq_end_hz = 38.0F,
                                  .duration_sec = 0.26F,
                                  .volume = 0.20F * audio_gain,
                                  .waveform = SynthWaveform::Noise,
                                  .delay_sec = 0.16F});
                audio_.play_tone({.freq_start_hz = 66.0F,
                                  .freq_end_hz = 20.0F,
                                  .duration_sec = 0.52F,
                                  .volume = 0.18F * audio_gain,
                                  .waveform = SynthWaveform::Triangle,
                                  .delay_sec = 0.18F});
                break;
            }
            case f1_racer::SfxId::PropBreak: {
                wope::f32 gain = 1.0F;
                if (event.has_pos) {
                    const auto cam =
                        wope::components::resolve_primary_camera(scene_.world().registry());
                    const wope::Vec2 cam_center =
                        cam.position +
                        wope::Vec2{static_cast<wope::f32>(f1_racer::kScreenWidth) * 0.5F,
                                   static_cast<wope::f32>(f1_racer::kPlayfieldHeight) * 0.5F};
                    gain = wope::compute_distance_attenuation(event.world_pos, cam_center,
                                                              0.0F, 280.0F, 0.0F);
                }
                if (gain > 0.08F) {
                    audio_.play_tone({.freq_start_hz = 320.0F * event.pitch_hint,
                                      .freq_end_hz = 95.0F,
                                      .duration_sec = 0.085F,
                                      .volume = 0.20F * gain,
                                      .waveform = SynthWaveform::Noise});
                }
                break;
            }
            case f1_racer::SfxId::RainAmbience:
            case f1_racer::SfxId::WindGust:
                // Continuous rain/breeze ambience is synthesized smoothly via AudioDevice::set_ambient_noise.
                break;
            case f1_racer::SfxId::Thunder:
                audio_.play_tone({.freq_start_hz = 115.0F * event.pitch_hint,
                                  .freq_end_hz = 28.0F,
                                  .duration_sec = 0.85F,
                                  .volume = 0.095F,
                                  .waveform = SynthWaveform::Noise,
                                  .delay_sec = 0.10F});
                audio_.play_tone({.freq_start_hz = 56.0F * event.pitch_hint,
                                  .freq_end_hz = 22.0F,
                                  .duration_sec = 0.92F,
                                  .volume = 0.075F,
                                  .waveform = SynthWaveform::Triangle,
                                  .delay_sec = 0.14F});
                break;
            case f1_racer::SfxId::WaterSpray:
                // Turned off: wet-corner spray buzz is muted so rain cornering stays clean.
                break;
        }
    }

    void rebuild_track_texture(f1_racer::WeatherType weather) {
        const bool already_current = has_track_tex_key_ && track_tex_.valid() &&
                                     track_tex_circuit_ == track_.id &&
                                     track_tex_weather_ == weather;
        if (!already_current) {
            renderer().destroy_texture(track_tex_);
            track_tex_ = {};
            const auto track_rgba = f1_racer::build_track_texture_rgba(track_, weather);
            track_tex_ = renderer().create_texture_rgba(
                f1_racer::kTrackTexWidth, f1_racer::kTrackTexHeight, track_rgba.data(),
                wope::TextureAlphaMode::Opaque);
            has_track_tex_key_ = true;
            track_tex_circuit_ = track_.id;
            track_tex_weather_ = weather;
        }
        track_tex_dirty_ = false;
        track_tex_debounce_ = 0.0F;
        auto& reg = scene_.world().registry();
        if (track_entity_ != entt::null && reg.valid(track_entity_) &&
            reg.all_of<wope::components::SpriteComponent>(track_entity_)) {
            auto& sp = reg.get<wope::components::SpriteComponent>(track_entity_);
            sp.texture = track_tex_;
            sp.visible = true;
        }
    }

    void spawn_track_and_cars(f1_racer::CircuitId circuit_id,
                              f1_racer::WeatherType weather,
                              f1_racer::RacePhase start_phase,
                              bool is_multiplayer,
                              wope::u32 human_count,
                              wope::u32 local_car_index,
                              wope::u64 match_seed) {
        auto& world = scene_.world();
        auto& reg = world.registry();

        if (track_entity_ != entt::null && reg.valid(track_entity_)) {
            reg.destroy(track_entity_);
            track_entity_ = entt::null;
        }
        for (auto e : car_entities_) {
            if (e != entt::null && reg.valid(e)) {
                reg.destroy(e);
            }
        }
        car_entities_.fill(entt::null);
        player_entity_ = entt::null;

        track_ = f1_racer::build_track(circuit_id);

        const bool is_menu_phase = (start_phase == f1_racer::RacePhase::CircuitSelect ||
                                    start_phase == f1_racer::RacePhase::MultiplayerLobby);
        const bool tex_matches = has_track_tex_key_ && track_tex_.valid() &&
                                 track_tex_circuit_ == circuit_id &&
                                 track_tex_weather_ == weather;
        if (!tex_matches && (!is_menu_phase || !track_tex_.valid())) {
            rebuild_track_texture(weather);
        } else if (!tex_matches && is_menu_phase) {
            track_tex_dirty_ = true;
            track_tex_debounce_ = 0.16F;
        } else {
            track_tex_dirty_ = false;
            track_tex_debounce_ = 0.0F;
        }

        if (overlay_system_ != nullptr) {
            overlay_system_->set_track(&track_);
        }

        const wope::u32 clamped_humans =
            std::max<wope::u32>(1U, std::min<wope::u32>(human_count, f1_racer::kCarCount));
        const wope::u32 clamped_local = std::min<wope::u32>(local_car_index, f1_racer::kCarCount - 1U);

        // Preserve user UI toggles across restarts.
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
            // Identical RNG seed across every peer before computing lap_pace_variance.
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
        if (visual_system_ != nullptr) {
            visual_system_->set_track(&track_);
            visual_system_->reset_transient();
        }

        // Track background entity (2048x1536 native art pixels).
        track_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(track_entity_, "TrackSurface");
        reg.emplace<wope::components::TransformComponent>(track_entity_);
        reg.emplace<wope::components::SpriteComponent>(
            track_entity_,
            wope::components::SpriteComponent{
                .texture = track_tex_,
                .source_rect = {0.0F, 0.0F, static_cast<wope::f32>(f1_racer::kTrackTexWidth),
                                static_cast<wope::f32>(f1_racer::kTrackTexHeight)},
                .size = {static_cast<wope::f32>(f1_racer::kTrackTexWidth),
                         static_cast<wope::f32>(f1_racer::kTrackTexHeight)},
                .origin = {0.0F, 0.0F},
                .sort_layer = -100,
                .visible = !track_tex_dirty_,
            });

        // Spawn 6 cars on the staggered 2x3 starting grid in canonical car_index order.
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
                car, wope::components::TransformComponent{.position = {slot.pos.x, slot.pos.y, 0.0F}});
            reg.emplace<wope::components::SpriteComponent>(
                car, wope::components::SpriteComponent{
                         .texture = car_sheet_tex_,
                         .source_rect = {0.0F,
                                         static_cast<wope::f32>(profile.livery_index *
                                                                f1_racer::kCarTireAnimFrames *
                                                                f1_racer::kCarSpriteSize),
                                         static_cast<wope::f32>(f1_racer::kCarSpriteSize),
                                         static_cast<wope::f32>(f1_racer::kCarSpriteSize)},
                         .size = {static_cast<wope::f32>(f1_racer::kCarSpriteSize),
                                  static_cast<wope::f32>(f1_racer::kCarSpriteSize)},
                         .origin = {static_cast<wope::f32>(f1_racer::kCarSpriteSize) * 0.5F,
                                    static_cast<wope::f32>(f1_racer::kCarSpriteSize) * 0.5F},
                         .sort_layer = 0,
                         .visible = true,
                     });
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

        // Sync sprite orientations immediately so grid looks sharp on frame 1.
        f1_racer::CarVisualSyncSystem sync_once{state_entity_, camera_entity_};
        sync_once.set_track(&track_);
        sync_once.update(reg, 0.0F);
        f1_racer::sort_race_standings(reg, state);

        if (reg.valid(camera_entity_)) {
            auto& follow = reg.get<wope::components::CameraFollow2DComponent>(camera_entity_);
            follow.target = player_entity_;
            follow.snap_next_frame = true;
            follow.target_look_offset = {0.0F, 0.0F};
            follow.shake_timer = 0.0F;
            follow.shake_max_duration = 0.0F;
            follow.shake_intensity = 0.0F;
            wope::systems::Camera2DSystem cam_once{};
            cam_once.update(reg, 0.0F);
        }

        const auto wp = f1_racer::get_weather_params(weather);
        wope::Log::write(wope::LogLevel::Info, "F1Racer",
                         std::string("LOADED CIRCUIT: ") + track_.name + " [" + wp.name + "]");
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

    void record_current_cup_race(const entt::registry& reg, f1_racer::RaceStateComponent& state) {
        std::array<bool, f1_racer::kCarCount> finished_flags{};
        for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
            const entt::entity car_e = car_entities_[i];
            if (car_e != entt::null && reg.valid(car_e) &&
                reg.all_of<f1_racer::RacerTimingComponent>(car_e)) {
                finished_flags[i] = reg.get<f1_racer::RacerTimingComponent>(car_e).finished;
            }
        }
        const wope::u32 fl_car =
            (state.overall_best_lap > 0.0F && state.overall_best_car < f1_racer::kCarCount)
                ? state.overall_best_car
                : f1_racer::kCarCount;
        cup_state_.record_race(state.standings, finished_flags, fl_car);
        if (cup_state_.completed) {
            state.results_tab = f1_racer::ResultsTab::CupStandings;
        }
    }

    void render_hud(const entt::registry& reg, const f1_racer::RaceStateComponent& state) {
        renderer().clear({14U, 17U, 24U, 255U});
        renderer().draw_rect_filled(
            {0.0F, static_cast<wope::f32>(f1_racer::kHudHeight) - 1.0F,
             static_cast<wope::f32>(f1_racer::kScreenWidth), 1.0F},
            kF1Red);

        if (!reg.valid(player_entity_)) {
            return;
        }
        const auto& timing = reg.get<f1_racer::RacerTimingComponent>(player_entity_);
        const auto& phys = reg.get<f1_racer::CarPhysicsComponent>(player_entity_);

        // Position pill.
        renderer().draw_rect_filled({3.0F, 3.0F, 26.0F, 13.0F}, kF1Red);
        char pos_buf[16]{};
        std::snprintf(pos_buf, sizeof(pos_buf), "P%u/%u", timing.position, f1_racer::kCarCount);
        draw_centered_text(renderer(), 16.0F, 7.0F, pos_buf, kTextWhite, 1);

        // Lap counter.
        const wope::u32 disp_lap =
            std::min(state.total_laps, timing.laps_completed + 1U);
        char lap_buf[16]{};
        std::snprintf(lap_buf, sizeof(lap_buf), "L%u/%u", disp_lap, state.total_laps);
        wope::draw_pixel_text(renderer(), {32.0F, 7.0F}, lap_buf, kTextWhite, 1);

        // Live lap timer.
        const std::string curr_str = f1_racer::format_lap_time(timing.current_lap_time);
        wope::draw_pixel_text(renderer(), {52.0F, 7.0F}, curr_str, kGold, 1);

        // Personal best.
        wope::draw_pixel_text(renderer(), {88.0F, 7.0F}, "PB", kGreen, 1);
        wope::draw_pixel_text(renderer(), {98.0F, 7.0F},
                              f1_racer::format_lap_time(timing.best_lap_time), kTextWhite, 1);

        // Overall fastest lap.
        wope::draw_pixel_text(renderer(), {134.0F, 7.0F}, "FL", kPurple, 1);
        wope::draw_pixel_text(renderer(), {144.0F, 7.0F},
                              f1_racer::format_lap_time(state.overall_best_lap), kTextWhite, 1);

        // Speedometer.
        char spd_buf[16]{};
        std::snprintf(spd_buf, sizeof(spd_buf), "%3dKM", f1_racer::speed_to_kmh(phys.forward_speed));
        wope::draw_pixel_text(renderer(), {181.0F, 7.0F}, spd_buf, kCyan, 1);

        // Car health gauge.
        const wope::f32 hp_ratio =
            phys.max_health > 0.0F ? std::clamp(phys.health / phys.max_health, 0.0F, 1.0F) : 0.0F;
        const wope::Color hp_col =
            hp_ratio > 0.50F ? kGreen : (hp_ratio > 0.25F ? kGold : kF1Red);
        wope::draw_pixel_text(renderer(), {209.0F, 7.0F}, "HP",
                              hp_ratio < 0.35F ? kF1Red : kTextMuted, 1);
        wope::ui::draw_progress_bar(renderer(), {220.0F, 6.0F, 40.0F, 7.0F}, hp_ratio, hp_col,
                                    {30U, 36U, 46U, 255U}, kPanelBorder);

        // ERS energy gauge.
        wope::draw_pixel_text(renderer(), {265.0F, 7.0F}, "ER",
                              phys.ers_active ? kGold : kTextMuted, 1);
        wope::ui::draw_progress_bar(renderer(), {276.0F, 6.0F, 39.0F, 7.0F}, phys.ers_energy,
                                    phys.ers_active ? kGold : kCyan, {30U, 36U, 46U, 255U},
                                    kPanelBorder);
    }

    void render_minimap(const entt::registry& reg) {
        constexpr wope::f32 kMapW = 64.0F;
        constexpr wope::f32 kMapH = 48.0F;
        constexpr wope::f32 kMapX = static_cast<wope::f32>(f1_racer::kScreenWidth) - kMapW - 6.0F;
        constexpr wope::f32 kMapY = static_cast<wope::f32>(f1_racer::kScreenHeight) - kMapH - 6.0F;

        draw_panel(renderer(), {kMapX, kMapY, kMapW, kMapH}, {14U, 18U, 24U, 255U}, kPanelBorder);

        const wope::f32 sx = (kMapW - 6.0F) / static_cast<wope::f32>(f1_racer::kTrackWidth);
        const wope::f32 sy = (kMapH - 6.0F) / static_cast<wope::f32>(f1_racer::kTrackHeight);
        const wope::usize n = track_.samples.size();
        for (wope::usize i = 0U; i < n; i += 4U) {
            const auto& a = track_.samples[i].pos;
            const auto& b = track_.samples[(i + 4U) % n].pos;
            renderer().draw_line(
                {kMapX + 3.0F + a.x * sx, kMapY + 3.0F + a.y * sy},
                {kMapX + 3.0F + b.x * sx, kMapY + 3.0F + b.y * sy},
                {118U, 128U, 142U, 255U});
        }
        if (!track_.samples.empty()) {
            const auto& s0 = track_.samples.front().pos;
            renderer().draw_rect_filled({kMapX + 2.0F + s0.x * sx, kMapY + 2.0F + s0.y * sy, 3.0F, 3.0F},
                                        kTextWhite);
        }

        const auto& roster = f1_racer::get_driver_roster();
        auto view = reg.view<const wope::components::TransformComponent,
                             const f1_racer::CarIdentityComponent>();
        for (auto e : view) {
            const auto& tf = view.get<const wope::components::TransformComponent>(e);
            const auto& id = view.get<const f1_racer::CarIdentityComponent>(e);
            const wope::f32 mx = kMapX + 3.0F + tf.position.x * sx;
            const wope::f32 my = kMapY + 3.0F + tf.position.y * sy;
            if (id.is_player) {
                renderer().draw_rect_filled({mx - 1.5F, my - 1.5F, 4.0F, 4.0F}, kGold);
            } else {
                renderer().draw_rect_filled({mx - 1.0F, my - 1.0F, 3.0F, 3.0F},
                                            roster[id.car_index].primary_color);
            }
        }
    }

    void render_lap_feed(const f1_racer::RaceStateComponent& state) {
        const wope::usize count = std::min<wope::usize>(4U, state.lap_log.size());
        const wope::f32 box_h = 10.0F + static_cast<wope::f32>(count) * 8.0F;
        const wope::f32 bx = 6.0F;
        const wope::f32 by = static_cast<wope::f32>(f1_racer::kScreenHeight) - box_h - 6.0F;

        draw_panel(renderer(), {bx, by, 108.0F, box_h}, {14U, 18U, 24U, 255U}, kPanelBorder);
        wope::draw_pixel_text(renderer(), {bx + 4.0F, by + 2.0F}, "LAP LOG", kTextMuted, 1);

        const auto& roster = f1_racer::get_driver_roster();
        const wope::usize start_idx = state.lap_log.size() - count;
        for (wope::usize i = 0U; i < count; ++i) {
            const auto& entry = state.lap_log[start_idx + i];
            const wope::f32 ry = by + 10.0F + static_cast<wope::f32>(i) * 8.0F;
            renderer().draw_rect_filled({bx + 4.0F, ry, 2.0F, 5.0F},
                                        roster[entry.car_index].primary_color);
            char line[32]{};
            std::snprintf(line, sizeof(line), "L%u %s %s", entry.lap_number,
                          roster[entry.car_index].code,
                          f1_racer::format_lap_time(entry.lap_time_sec).c_str());
            wope::Color col = entry.is_player ? kCyan : kTextWhite;
            if (entry.is_overall_best) {
                col = kPurple;
            } else if (entry.is_personal_best && entry.is_player) {
                col = kGreen;
            }
            wope::draw_pixel_text(renderer(), {bx + 8.0F, ry}, line, col, 1);
            if (entry.is_overall_best) {
                wope::draw_pixel_text(renderer(), {bx + 94.0F, ry}, "FL", kPurple, 1);
            } else if (entry.is_personal_best) {
                wope::draw_pixel_text(renderer(), {bx + 94.0F, ry}, "PB", kGreen, 1);
            }
        }
    }

    void render_player_banner(const f1_racer::RaceStateComponent& state) {
        const wope::Vec2 sz = wope::measure_pixel_text(state.player_banner_text, 1);
        const wope::f32 w = sz.x + 16.0F;
        const wope::f32 x = std::round((static_cast<wope::f32>(f1_racer::kScreenWidth) - w) * 0.5F);
        draw_panel(renderer(), {x, 28.0F, w, 15.0F}, kPanelBg, state.player_banner_color);
        draw_centered_text(renderer(), 160.0F, 33.0F, state.player_banner_text,
                           state.player_banner_color, 1);
    }

    void render_start_lights(wope::u32 lights_lit, bool go_green) {
        const wope::f32 bx = 92.0F;
        const wope::f32 by = 40.0F;
        draw_panel(renderer(), {bx, by, 136.0F, 34.0F}, {16U, 18U, 24U, 255U}, kPanelBorder);
        for (wope::u32 i = 0U; i < 5U; ++i) {
            const wope::f32 lx = bx + 12.0F + static_cast<wope::f32>(i) * 24.0F;
            const wope::f32 ly = by + 7.0F;
            wope::Color fill{42U, 46U, 54U, 255U};
            if (go_green) {
                fill = kGreen;
            } else if (i < lights_lit) {
                fill = kF1Red;
            }
            renderer().draw_rect_filled({lx, ly, 16.0F, 16.0F}, fill);
            renderer().draw_rect_outline({lx, ly, 16.0F, 16.0F}, {10U, 12U, 16U, 255U});
        }
        draw_centered_text(renderer(), 160.0F, by + 26.0F,
                           go_green ? "LIGHTS OUT! GO!" : "HOLD FOR LIGHTS OUT",
                           go_green ? kGreen : kTextMuted, 1);
    }

    void draw_weather_icon(wope::f32 x, wope::f32 y, f1_racer::WeatherType weather,
                           wope::f32 clock) {
        if (weather == f1_racer::WeatherType::Sunshine) {
            const wope::Color sun_core{255U, 244U, 132U, 255U};
            const wope::Color sun_gold{250U, 198U, 42U, 255U};
            const wope::Color sun_ray{255U, 224U, 88U, 255U};
            renderer().draw_rect_filled({x + 2.0F, y + 2.0F, 5.0F, 5.0F}, sun_gold);
            renderer().draw_rect_filled({x + 3.0F, y + 3.0F, 3.0F, 3.0F}, sun_core);
            const bool diag = (static_cast<wope::i32>(clock * 3.0F) & 1) == 0;
            if (diag) {
                renderer().draw_point({x + 4.0F, y}, sun_ray);
                renderer().draw_point({x + 4.0F, y + 8.0F}, sun_ray);
                renderer().draw_point({x, y + 4.0F}, sun_ray);
                renderer().draw_point({x + 8.0F, y + 4.0F}, sun_ray);
                renderer().draw_point({x + 1.0F, y + 1.0F}, sun_gold);
                renderer().draw_point({x + 7.0F, y + 1.0F}, sun_gold);
                renderer().draw_point({x + 1.0F, y + 7.0F}, sun_gold);
                renderer().draw_point({x + 7.0F, y + 7.0F}, sun_gold);
            } else {
                renderer().draw_point({x + 4.0F, y + 1.0F}, sun_ray);
                renderer().draw_point({x + 4.0F, y + 7.0F}, sun_ray);
                renderer().draw_point({x + 1.0F, y + 4.0F}, sun_ray);
                renderer().draw_point({x + 7.0F, y + 4.0F}, sun_ray);
                renderer().draw_point({x, y + 1.0F}, sun_ray);
                renderer().draw_point({x + 8.0F, y + 1.0F}, sun_ray);
                renderer().draw_point({x, y + 7.0F}, sun_ray);
                renderer().draw_point({x + 8.0F, y + 7.0F}, sun_ray);
            }
        } else if (weather == f1_racer::WeatherType::Cloudy) {
            const wope::f32 bob = (std::sin(clock * 2.2F) > 0.35F) ? 1.0F : 0.0F;
            const wope::Color cloud_hi{214U, 228U, 240U, 255U};
            const wope::Color cloud_mid{156U, 178U, 198U, 255U};
            const wope::Color cloud_lo{108U, 128U, 148U, 255U};
            renderer().draw_rect_filled({x + 2.0F, y + 2.0F + bob, 4.0F, 2.0F}, cloud_hi);
            renderer().draw_rect_filled({x + 1.0F, y + 3.0F + bob, 7.0F, 3.0F}, cloud_mid);
            renderer().draw_rect_filled({x + 2.0F, y + 3.0F + bob, 5.0F, 1.0F}, cloud_hi);
            renderer().draw_rect_filled({x + 1.0F, y + 5.0F + bob, 7.0F, 1.0F}, cloud_lo);
        } else {
            // Storm cloud + animated falling pixel raindrops.
            const wope::Color storm_hi{142U, 166U, 192U, 255U};
            const wope::Color storm_lo{82U, 102U, 126U, 255U};
            const wope::Color drop_col{108U, 206U, 255U, 255U};
            renderer().draw_rect_filled({x + 2.0F, y + 1.0F, 4.0F, 2.0F}, storm_hi);
            renderer().draw_rect_filled({x + 1.0F, y + 2.0F, 7.0F, 3.0F}, storm_lo);
            renderer().draw_rect_filled({x + 2.0F, y + 2.0F, 5.0F, 1.0F}, storm_hi);
            const wope::i32 step = static_cast<wope::i32>(clock * 8.0F) % 3;
            for (wope::i32 d = 0; d < 3; ++d) {
                const wope::f32 dy = static_cast<wope::f32>((step + d) % 3);
                const wope::f32 dx = x + 2.0F + static_cast<wope::f32>(d) * 2.5F - dy * 0.5F;
                renderer().draw_point({dx, y + 6.0F + dy}, drop_col);
            }
        }
    }

    void render_weather_screen_fx(const f1_racer::RaceStateComponent& state,
                                  const wope::RectF& playfield) {
        constexpr wope::f32 kS = f1_racer::kWorldArtScaleF;
        if (state.weather == f1_racer::WeatherType::Sunshine) {
            // Warm golden cutout-dithered sunbeams slanting gently from top-right sky corner.
            const wope::f32 sway = std::sin(state.visual_clock * 0.9F) * 6.0F * kS;
            const wope::Color beam_col{255U, 240U, 162U, 255U};
            renderer().draw_dithered_triangle(
                {playfield.x + playfield.w - 6.0F * kS, playfield.y},
                {playfield.x + playfield.w - 84.0F * kS + sway, playfield.y + 84.0F * kS},
                {playfield.x + playfield.w - 42.0F * kS + sway, playfield.y + 92.0F * kS},
                beam_col, 6U);
            renderer().draw_dithered_triangle(
                {playfield.x + playfield.w, playfield.y + 10.0F * kS},
                {playfield.x + playfield.w - 36.0F * kS - sway * 0.5F, playfield.y + 72.0F * kS},
                {playfield.x + playfield.w - 8.0F * kS - sway * 0.5F, playfield.y + 76.0F * kS},
                beam_col, 6U);
        } else if (state.weather == f1_racer::WeatherType::Cloudy) {
            // Subtle cool overcast haze fringe along top playfield edge (cutout pixel dither).
            const wope::Color haze{96U, 114U, 134U, 255U};
            const wope::i32 phase = static_cast<wope::i32>(state.visual_clock * 12.0F * kS);
            for (wope::i32 row = 0; row < 6; ++row) {
                const wope::i32 stride = 4 + row * 2;
                for (wope::i32 px = (phase + row * 3) % stride;
                     px < static_cast<wope::i32>(playfield.w); px += stride) {
                    renderer().draw_point({playfield.x + static_cast<wope::f32>(px),
                                           playfield.y + static_cast<wope::f32>(row)},
                                          haze);
                }
            }
        } else {
            // Fast crisp screen-space foreground rain streaks + occasional cool lightning sky flash.
            for (wope::u32 i = 0U; i < 32U; ++i) {
                const wope::u32 h = wope::hash_2d(i, 9973U, 41U);
                wope::f32 rx =
                    std::fmod(static_cast<wope::f32>(h % f1_racer::kDisplayWidth) -
                                  state.visual_clock * 96.0F * kS,
                              playfield.w);
                if (rx < 0.0F) {
                    rx += playfield.w;
                }
                wope::f32 ry =
                    std::fmod(static_cast<wope::f32>((h >> 9U) % f1_racer::kDisplayPlayfieldHeight) +
                                  state.visual_clock * 320.0F * kS,
                              playfield.h);
                if (ry < 0.0F) {
                    ry += playfield.h;
                }
                const wope::Vec2 p0{playfield.x + rx, playfield.y + ry};
                const wope::Vec2 p1{p0.x - 3.0F * kS,
                                    std::min(playfield.y + playfield.h - 1.0F, p0.y + 10.0F * kS)};
                renderer().draw_line(p0, p1, {210U, 238U, 255U, 255U});
            }

            if (lightning_flash_timer_ > 0.0F) {
                const wope::Color bolt_col =
                    lightning_flash_timer_ > 0.09F ? wope::Color{228U, 244U, 255U, 255U}
                                                   : wope::Color{112U, 186U, 255U, 255U};
                const wope::f32 thick = (lightning_flash_timer_ > 0.09F ? 3.0F : 1.0F) * kS;
                wope::ui::draw_border_flash(renderer(), playfield, thick, bolt_col);
                if (lightning_flash_timer_ > 0.105F) {
                    // Brief diagonal cutout-dithered sky flash in upper corner (never blinds center).
                    renderer().draw_dithered_triangle(
                        {playfield.x, playfield.y},
                        {playfield.x + playfield.w, playfield.y},
                        {playfield.x + playfield.w * 0.5F, playfield.y + 44.0F * kS},
                        {216U, 238U, 255U, 255U}, 4U);
                }
            }
        }
    }

    void render_weather_badge(const f1_racer::RaceStateComponent& state) {
        const auto wp = f1_racer::get_weather_params(state.weather);
        constexpr wope::f32 kBadgeW = 58.0F;
        constexpr wope::f32 kBadgeH = 15.0F;
        constexpr wope::f32 kBadgeX = static_cast<wope::f32>(f1_racer::kScreenWidth) - kBadgeW - 6.0F;
        constexpr wope::f32 kBadgeY = 24.0F;

        draw_panel(renderer(), {kBadgeX, kBadgeY, kBadgeW, kBadgeH}, {14U, 18U, 24U, 255U},
                   wp.badge_color);
        draw_weather_icon(kBadgeX + 4.0F, kBadgeY + 3.0F, state.weather, state.visual_clock);
        wope::draw_pixel_text(renderer(), {kBadgeX + 16.0F, kBadgeY + 5.0F}, wp.short_name,
                              wp.badge_color, 1);
    }

    void render_weather_forecast(const f1_racer::RaceStateComponent& state) {
        const auto wp = f1_racer::get_weather_params(state.weather);
        constexpr wope::f32 kW = 116.0F;
        constexpr wope::f32 kH = 26.0F;
        constexpr wope::f32 kX = 102.0F;
        constexpr wope::f32 kY = 78.0F;

        draw_panel(renderer(), {kX, kY, kW, kH}, {16U, 20U, 28U, 255U}, wp.badge_color);
        draw_weather_icon(kX + 7.0F, kY + 8.0F, state.weather, state.visual_clock);

        char title[32]{};
        std::snprintf(title, sizeof(title), "WEATHER: %s", wp.name);
        wope::draw_pixel_text(renderer(), {kX + 20.0F, kY + 5.0F}, title, wp.badge_color, 1);
        wope::draw_pixel_text(renderer(), {kX + 20.0F, kY + 15.0F}, wp.hud_hint, kTextWhite, 1);
    }

    void render_track_preview(wope::f32 x, wope::f32 y, wope::f32 w, wope::f32 h,
                              wope::Color border_col) {
        draw_panel(renderer(), {x, y, w, h}, {10U, 13U, 19U, 255U}, border_col);
        const wope::usize n = track_.samples.size();
        if (n < 4U) {
            return;
        }
        const wope::f32 sx = (w - 8.0F) / static_cast<wope::f32>(f1_racer::kTrackWidth);
        const wope::f32 sy = (h - 8.0F) / static_cast<wope::f32>(f1_racer::kTrackHeight);
        for (wope::usize i = 0U; i < n; i += 3U) {
            const auto& a = track_.samples[i];
            const auto& b = track_.samples[(i + 3U) % n];
            const wope::Color seg_col =
                a.is_bridge ? wope::Color{250U, 196U, 64U, 255U}
                            : (track_.palette.is_ice_track
                                   ? wope::Color{124U, 222U, 255U, 255U}
                                   : wope::Color{198U, 210U, 224U, 255U});
            renderer().draw_line(
                {x + 4.0F + a.pos.x * sx, y + 4.0F + a.pos.y * sy},
                {x + 4.0F + b.pos.x * sx, y + 4.0F + b.pos.y * sy}, seg_col);
        }
        const auto& s0 = track_.samples.front().pos;
        renderer().draw_rect_filled({x + 2.5F + s0.x * sx, y + 2.5F + s0.y * sy, 3.0F, 3.0F},
                                    kF1Red);
    }

    void render_circuit_select(const f1_racer::RaceStateComponent& state) {
        const f1_racer::CupId active_cup = f1_racer::cup_of_circuit(state.circuit_id);
        const auto cup_info = f1_racer::get_cup_info(active_cup);
        const auto summary = f1_racer::get_circuit_summary(state.circuit_id);

        draw_panel(renderer(), {18.0F, 22.0F, 284.0F, 196.0F}, kPanelBg, cup_info.accent_color);
        renderer().draw_rect_filled({19.0F, 23.0F, 282.0F, 18.0F}, kF1Red);
        draw_centered_text(renderer(), 160.0F, 27.0F, "WOPE F1 GRAND PRIX", kTextWhite, 2);

        // 3 Cup selector tabs.
        for (wope::u32 c = 0U; c < f1_racer::kCupCount; ++c) {
            const auto cid = static_cast<f1_racer::CupId>(c);
            const auto info = f1_racer::get_cup_info(cid);
            const bool cup_sel = (cid == active_cup);
            const wope::f32 tx = 25.0F + static_cast<wope::f32>(c) * 91.0F;
            draw_panel(renderer(), {tx, 46.0F, 88.0F, 15.0F}, cup_sel ? kPanelAlt : kBgDark,
                       cup_sel ? info.accent_color : kPanelBorder);
            char clbl[24]{};
            std::snprintf(clbl, sizeof(clbl), "CUP %u %s", c + 1U, info.short_name);
            draw_centered_text(renderer(), tx + 44.0F, 51.0F, clbl,
                               cup_sel ? info.accent_color : kTextMuted, 1);
        }

        // 4 Track cards inside the active cup.
        for (wope::u32 i = 0U; i < f1_racer::kTracksPerCup; ++i) {
            const f1_racer::CircuitId cid = cup_info.circuits[i];
            const auto csum = f1_racer::get_circuit_summary(cid);
            const bool sel = (state.circuit_id == cid);
            const wope::f32 cx = 25.0F + static_cast<wope::f32>(i) * 68.0F;
            draw_panel(renderer(), {cx, 66.0F, 65.0F, 24.0F}, sel ? kPanelAlt : kBgDark,
                       sel ? kGold : kPanelBorder);
            char label[20]{};
            std::snprintf(label, sizeof(label), "%u %s", i + 1U, csum.short_name);
            draw_centered_text(renderer(), cx + 32.5F, 71.0F, label, sel ? kGold : kTextMuted, 1);
            draw_centered_text(renderer(), cx + 32.5F, 80.0F, csum.tag,
                               sel ? csum.tag_color : kTextMuted, 1);
        }

        // Selected track details (left) + live spline layout preview (right).
        wope::draw_pixel_text(renderer(), {26.0F, 98.0F}, track_.name, kTextWhite, 1);
        wope::draw_pixel_text(renderer(), {26.0F, 108.0F}, track_.subtitle, kTextMuted, 1);
        wope::draw_pixel_text(renderer(), {26.0F, 120.0F}, "3 LAPS  6 DRIVERS  START P4", kCyan, 1);

        // Mode toggle badge (Single Race vs 4-Race Cup Championship).
        const wope::Color mode_col = cup_mode_selected_ ? cup_info.accent_color : kGold;
        draw_panel(renderer(), {26.0F, 130.0F, 184.0F, 13.0F}, kBgDark, mode_col);
        const char* mode_lbl =
            cup_mode_selected_ ? "MODE: CUP GP (4 RACES)   (C)" : "MODE: SINGLE RACE        (C)";
        wope::draw_pixel_text(renderer(), {32.0F, 134.0F}, mode_lbl, mode_col, 1);

        wope::draw_pixel_text(renderer(), {26.0F, 148.0F}, "WEATHER: RANDOM (SUN/CLD/RAIN)",
                              f1_racer::get_weather_params(state.weather).badge_color, 1);

        render_track_preview(220.0F, 96.0F, 74.0F, 56.0F, summary.tag_color);

        // Controls & call to action.
        draw_centered_text(renderer(), 160.0F, 166.0F,
                           "UP/DN: CUP   L/R OR 1-4: TRACK   C: MODE", kTextMuted, 1);
        draw_centered_text(renderer(), 160.0F, 178.0F,
                           "WASD/ARROWS: DRIVE   SHIFT: ERS   M: MAP", kTextMuted, 1);
        const char* cta = cup_mode_selected_ ? "SPACE/ENTER: START 4-RACE CUP (R1/4)"
                                             : "PRESS SPACE OR ENTER TO RACE";
        draw_centered_text(renderer(), 160.0F, 198.0F, cta, kGold, 1);
    }

    void render_paused_overlay(const f1_racer::RaceStateComponent& state) {
        const auto wp = f1_racer::get_weather_params(state.weather);
        const auto cup_info = f1_racer::get_cup_info(f1_racer::cup_of_circuit(state.circuit_id));
        draw_panel(renderer(), {76.0F, 72.0F, 168.0F, 88.0F}, kPanelBg, kGold);
        draw_centered_text(renderer(), 160.0F, 81.0F, "PAUSED", kGold, 2);
        char tbuf[48]{};
        std::snprintf(tbuf, sizeof(tbuf), "%s - %s", cup_info.short_name, track_.short_name);
        draw_centered_text(renderer(), 160.0F, 100.0F, tbuf, cup_info.accent_color, 1);
        char wbuf[40]{};
        std::snprintf(wbuf, sizeof(wbuf), "WEATHER: %s", wp.name);
        draw_centered_text(renderer(), 160.0F, 112.0F, wbuf, wp.badge_color, 1);
        draw_centered_text(renderer(), 160.0F, 126.0F, "P / ENTER: RESUME", kTextWhite, 1);
        draw_centered_text(renderer(), 160.0F, 138.0F,
                           cup_state_.active ? "R: RETRY RACE  C: EXIT CUP"
                                             : "R: RESTART   C: CUP MENU",
                           kTextMuted, 1);
        if (cup_state_.active) {
            char cbuf[32]{};
            std::snprintf(cbuf, sizeof(cbuf), "CUP RACE %u/%u", cup_state_.race_index + 1U,
                          f1_racer::kTracksPerCup);
            draw_centered_text(renderer(), 160.0F, 148.0F, cbuf, cup_info.accent_color, 1);
        } else {
            draw_centered_text(renderer(), 160.0F, 148.0F, "1-4: CUP TRACKS", kTextMuted, 1);
        }
    }

    void render_net_telemetry(const f1_racer::RaceStateComponent& state) {
        const auto* rb = online_.rollback();
        if (rb == nullptr) {
            return;
        }
        const auto& stats = rb->stats();
        wope::ui::draw_net_telemetry_badge(renderer(), {4.0F, 24.0F}, online_.max_peer_rtt_ms(),
                                           stats.rollback_count, stats.desync_count, kCyan, kF1Red,
                                           {14U, 18U, 24U, 255U});

        if (state.mp_finish_active) {
            const wope::u32 secs_left =
                static_cast<wope::u32>(std::ceil(std::max(0.0F, state.mp_finish_timer)));
            char fin_buf[32]{};
            std::snprintf(fin_buf, sizeof(fin_buf), "FINISH %uS", secs_left);
            draw_panel(renderer(), {118.0F, 48.0F, 84.0F, 15.0F}, kPanelBg, kGold);
            draw_centered_text(renderer(), 160.0F, 53.0F, fin_buf, kGold, 1);
        }
    }

    void render_multiplayer_lobby(const f1_racer::RaceStateComponent& state) {
        draw_panel(renderer(), {26.0F, 34.0F, 268.0F, 178.0F}, kPanelBg, kCyan);
        renderer().draw_rect_filled({27.0F, 35.0F, 266.0F, 18.0F}, kF1Red);
        draw_centered_text(renderer(), 160.0F, 41.0F, "ONLINE MULTIPLAYER LOBBY", kTextWhite, 1);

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
        std::snprintf(room_buf, sizeof(room_buf), "ROOM: %s   %s", room_str.c_str(), status_lbl);
        draw_centered_text(renderer(), 160.0F, 59.0F, room_buf, kGold, 1);

        const auto cup_info = f1_racer::get_cup_info(f1_racer::cup_of_circuit(state.circuit_id));
        const auto csum = f1_racer::get_circuit_summary(state.circuit_id);
        char track_buf[64]{};
        std::snprintf(track_buf, sizeof(track_buf), "%s  -  %s (%s)", cup_info.short_name,
                      track_.short_name, csum.tag);
        draw_centered_text(renderer(), 160.0F, 70.0F, track_buf, kCyan, 1);

        const auto& roster = f1_racer::get_driver_roster();
        const wope::u32 local_slot = online_.local_slot();
        for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
            const wope::f32 ry = 84.0F + static_cast<wope::f32>(i) * 16.0F;
            const bool occupied = sess != nullptr && sess->members()[i].occupied;
            const bool ready = occupied && sess->members()[i].ready;
            const bool member_host = occupied && sess->members()[i].is_host;
            const bool is_you = occupied && (i == local_slot);

            const wope::Color bg =
                is_you ? wope::Color{24U, 44U, 58U, 255U}
                       : ((i & 1U) == 0U ? kPanelAlt : kBgDark);
            draw_panel(renderer(), {38.0F, ry, 244.0F, 13.0F}, bg,
                       is_you ? kCyan : kPanelBorder);
            renderer().draw_rect_filled({41.0F, ry + 3.0F, 3.0F, 7.0F}, roster[i].primary_color);

            char slot_buf[48]{};
            std::snprintf(slot_buf, sizeof(slot_buf), "P%u %s", i + 1U,
                          occupied ? (is_you ? "YOU" : "DRIVER") : "AI BOT");
            wope::draw_pixel_text(renderer(), {48.0F, ry + 4.0F}, slot_buf,
                                  occupied ? (is_you ? kCyan : kTextWhite) : kTextMuted, 1);

            if (member_host) {
                wope::draw_pixel_text(renderer(), {152.0F, ry + 4.0F}, "HOST", kGold, 1);
            }

            const char* ready_lbl = occupied ? (ready ? "READY" : "WAIT") : "OPEN";
            const wope::Color ready_col = occupied ? (ready ? kGreen : kGold) : kTextMuted;
            wope::draw_pixel_text(renderer(), {242.0F, ry + 4.0F}, ready_lbl, ready_col, 1);
        }

        const char* hint = is_host ? "UP/DN: CUP  1-4/L/R: TRACK  ENTER: START"
                                   : "SPACE: READY   ESC: LEAVE";
        draw_centered_text(renderer(), 160.0F, 190.0F, hint, kGold, 1);
    }

    void render_results_screen(const entt::registry& reg,
                               const f1_racer::RaceStateComponent& state) {
        const bool show_cup = (!state.is_multiplayer && cup_state_.active);
        const auto cup_info = f1_racer::get_cup_info(
            show_cup ? cup_state_.cup_id : f1_racer::cup_of_circuit(state.circuit_id));

        draw_panel(renderer(), {10.0F, 24.0F, 300.0F, 206.0F}, kPanelBg,
                   show_cup ? cup_info.accent_color : kPanelBorder);
        renderer().draw_rect_filled({11.0F, 25.0F, 298.0F, 18.0F}, kF1Red);

        const char* title = "RACE CLASSIFICATION";
        if (state.results_tab == f1_racer::ResultsTab::LapLog) {
            title = "COMPLETE LAP LOG";
        } else if (state.results_tab == f1_racer::ResultsTab::CupStandings && show_cup) {
            title = cup_state_.completed ? "CUP FINAL PODIUM" : "CUP STANDINGS";
        }
        const auto wp = f1_racer::get_weather_params(state.weather);
        wope::draw_pixel_text(renderer(), {18.0F, 31.0F}, title, kTextWhite, 1);

        char header_track[32]{};
        if (show_cup) {
            std::snprintf(header_track, sizeof(header_track), "%s R%u/%u", track_.short_name,
                          cup_state_.race_index + 1U, f1_racer::kTracksPerCup);
        } else {
            std::snprintf(header_track, sizeof(header_track), "%s", track_.short_name);
        }
        wope::draw_pixel_text(renderer(), {168.0F, 31.0F}, header_track, kGold, 1);
        draw_panel(renderer(), {238.0F, 27.0F, 64.0F, 13.0F}, kPanelBg, wp.badge_color);
        draw_weather_icon(242.0F, 29.0F, state.weather, state.visual_clock);
        wope::draw_pixel_text(renderer(), {254.0F, 31.0F}, wp.short_name, wp.badge_color, 1);

        // Tab indicator pills.
        const bool lb_active = (state.results_tab == f1_racer::ResultsTab::Leaderboard);
        const bool log_active = (state.results_tab == f1_racer::ResultsTab::LapLog);
        const bool cup_active = (state.results_tab == f1_racer::ResultsTab::CupStandings && show_cup);

        draw_panel(renderer(), {16.0F, 48.0F, 76.0F, 13.0F}, lb_active ? kPanelAlt : kBgDark,
                   lb_active ? kGold : kPanelBorder);
        draw_centered_text(renderer(), 54.0F, 52.0F, "RACE", lb_active ? kGold : kTextMuted, 1);

        draw_panel(renderer(), {96.0F, 48.0F, 64.0F, 13.0F}, log_active ? kPanelAlt : kBgDark,
                   log_active ? kGold : kPanelBorder);
        draw_centered_text(renderer(), 128.0F, 52.0F, "LAP LOG", log_active ? kGold : kTextMuted,
                           1);

        if (show_cup) {
            draw_panel(renderer(), {164.0F, 48.0F, 64.0F, 13.0F}, cup_active ? kPanelAlt : kBgDark,
                       cup_active ? cup_info.accent_color : kPanelBorder);
            draw_centered_text(renderer(), 196.0F, 52.0F, "CUP PTS",
                               cup_active ? cup_info.accent_color : kTextMuted, 1);
        }

        char laps_tag[32]{};
        std::snprintf(laps_tag, sizeof(laps_tag), "%u LAPS LOGGED",
                      static_cast<wope::u32>(state.lap_log.size()));
        wope::draw_pixel_text(renderer(), {234.0F, 52.0F}, laps_tag, kTextMuted, 1);

        const auto& roster = f1_racer::get_driver_roster();

        if (cup_active) {
            renderer().draw_rect_filled({16.0F, 66.0F, 288.0F, 11.0F}, kBgDark);
            wope::draw_pixel_text(renderer(), {18.0F, 69.0F}, "POS", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {40.0F, 69.0F}, "DRIVER", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {138.0F, 69.0F}, "WINS", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {174.0F, 69.0F}, "FL", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {204.0F, 69.0F}, "RACE", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {252.0F, 69.0F}, "TOTAL", kTextMuted, 1);

            for (wope::u32 slot = 0U; slot < f1_racer::kCarCount; ++slot) {
                const wope::u32 car_idx = cup_state_.standings[slot];
                const auto& profile = roster[car_idx];
                const bool is_local = profile.is_player;
                const wope::f32 ry = 80.0F + static_cast<wope::f32>(slot) * 16.0F;
                const wope::Color row_bg =
                    is_local ? wope::Color{24U, 44U, 58U, 255U}
                             : ((slot & 1U) == 0U ? kPanelAlt : kPanelBg);
                renderer().draw_rect_filled({16.0F, ry, 288.0F, 14.0F}, row_bg);
                if (is_local) {
                    renderer().draw_rect_outline({16.0F, ry, 288.0F, 14.0F}, kCyan);
                }

                const wope::Color pos_col = slot == 0U ? kGold
                                                       : (slot == 1U ? kSilver
                                                                     : (slot == 2U ? kBronze
                                                                                   : kTextWhite));
                char pbuf[8]{};
                std::snprintf(pbuf, sizeof(pbuf), "P%u", slot + 1U);
                wope::draw_pixel_text(renderer(), {18.0F, ry + 4.0F}, pbuf, pos_col, 1);
                renderer().draw_rect_filled({33.0F, ry + 3.0F, 3.0F, 8.0F}, profile.primary_color);
                wope::draw_pixel_text(renderer(), {40.0F, ry + 4.0F}, profile.name,
                                      is_local ? kCyan : kTextWhite, 1);

                char wbuf[12]{};
                std::snprintf(wbuf, sizeof(wbuf), "%u", cup_state_.wins[car_idx]);
                wope::draw_pixel_text(renderer(), {144.0F, ry + 4.0F}, wbuf, kGold, 1);

                char flb[12]{};
                std::snprintf(flb, sizeof(flb), "%u", cup_state_.fastest_laps[car_idx]);
                wope::draw_pixel_text(renderer(), {176.0F, ry + 4.0F}, flb, kPurple, 1);

                char rbuf[16]{};
                std::snprintf(rbuf, sizeof(rbuf), "+%u PTS", cup_state_.last_race_points[car_idx]);
                wope::draw_pixel_text(renderer(), {204.0F, ry + 4.0F}, rbuf, kGreen, 1);

                char tbuf[16]{};
                std::snprintf(tbuf, sizeof(tbuf), "%u PTS", cup_state_.total_points[car_idx]);
                wope::draw_pixel_text(renderer(), {252.0F, ry + 4.0F}, tbuf,
                                      slot == 0U ? kGold : kTextWhite, 1);
            }
        } else if (lb_active) {
            // Table header.
            renderer().draw_rect_filled({16.0F, 66.0F, 288.0F, 11.0F}, kBgDark);
            wope::draw_pixel_text(renderer(), {18.0F, 69.0F}, "POS", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {38.0F, 69.0F}, "DRV", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {58.0F, 69.0F}, "L1", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {94.0F, 69.0F}, "L2", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {130.0F, 69.0F}, "L3", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {168.0F, 69.0F}, "BEST", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {208.0F, 69.0F}, "TOTAL", kTextMuted, 1);
            wope::draw_pixel_text(renderer(), {250.0F, 69.0F}, "GAP", kTextMuted, 1);

            wope::f32 leader_time = 0.0F;
            for (wope::u32 slot = 0U; slot < f1_racer::kCarCount; ++slot) {
                const wope::u32 car_idx = state.standings[slot];
                const entt::entity car_e = car_entities_[car_idx];
                if (!reg.valid(car_e)) {
                    continue;
                }
                const auto& timing = reg.get<f1_racer::RacerTimingComponent>(car_e);
                const auto& id = reg.get<f1_racer::CarIdentityComponent>(car_e);
                const auto& profile = roster[car_idx];
                const bool is_local =
                    state.is_multiplayer ? (car_idx == state.local_car_index) : profile.is_player;
                if (slot == 0U && timing.finished) {
                    leader_time = timing.finish_time;
                }

                const wope::f32 ry = 80.0F + static_cast<wope::f32>(slot) * 16.0F;
                const wope::Color row_bg =
                    is_local ? wope::Color{24U, 44U, 58U, 255U}
                             : ((slot & 1U) == 0U ? kPanelAlt : kPanelBg);
                renderer().draw_rect_filled({16.0F, ry, 288.0F, 14.0F}, row_bg);
                if (is_local) {
                    renderer().draw_rect_outline({16.0F, ry, 288.0F, 14.0F}, kCyan);
                }

                const wope::Color pos_col = slot == 0U ? kGold
                                                       : (slot == 1U ? kSilver
                                                                     : (slot == 2U ? kBronze
                                                                                   : kTextWhite));
                char pbuf[8]{};
                std::snprintf(pbuf, sizeof(pbuf), "P%u", slot + 1U);
                wope::draw_pixel_text(renderer(), {18.0F, ry + 4.0F}, pbuf, pos_col, 1);

                renderer().draw_rect_filled({31.0F, ry + 3.0F, 3.0F, 8.0F}, profile.primary_color);
                char drv_buf[8]{};
                if (state.is_multiplayer && id.is_human) {
                    std::snprintf(drv_buf, sizeof(drv_buf), "P%u", car_idx + 1U);
                } else {
                    std::snprintf(drv_buf, sizeof(drv_buf), "%s", profile.code);
                }
                wope::draw_pixel_text(renderer(), {38.0F, ry + 4.0F}, drv_buf,
                                      is_local ? kCyan : kTextWhite, 1);

                for (wope::usize li = 0U; li < 3U; ++li) {
                    const wope::f32 lx = 58.0F + static_cast<wope::f32>(li) * 36.0F;
                    const wope::f32 lt = li < timing.lap_times.size() ? timing.lap_times[li] : 0.0F;
                    const bool is_best = (lt > 0.0F && std::abs(lt - timing.best_lap_time) < 0.001F);
                    const bool is_fl =
                        (lt > 0.0F && car_idx == state.overall_best_car &&
                         (li + 1U) == state.overall_best_lap_num);
                    wope::draw_pixel_text(renderer(), {lx, ry + 4.0F},
                                          f1_racer::format_lap_time(lt),
                                          is_fl ? kPurple : (is_best ? kGreen : kTextWhite), 1);
                }

                const bool has_fl = (car_idx == state.overall_best_car && state.overall_best_lap > 0.0F);
                wope::draw_pixel_text(renderer(), {168.0F, ry + 4.0F},
                                      f1_racer::format_lap_time(timing.best_lap_time),
                                      has_fl ? kPurple : kGreen, 1);

                const std::string total_str =
                    timing.finished ? f1_racer::format_lap_time(timing.finish_time) : "DNF";
                wope::draw_pixel_text(renderer(), {208.0F, ry + 4.0F}, total_str, kTextWhite, 1);

                const std::string gap_str =
                    slot == 0U
                        ? std::string("LEADER")
                        : (timing.finished
                               ? f1_racer::format_gap_time(std::max(0.0F, timing.finish_time - leader_time))
                               : std::string("DNF"));
                wope::draw_pixel_text(renderer(), {250.0F, ry + 4.0F}, gap_str,
                                      slot == 0U ? kGold : kTextMuted, 1);

                if (has_fl) {
                    wope::draw_pixel_text(renderer(), {288.0F, ry + 4.0F}, "FL", kPurple, 1);
                }
            }
        } else {
            // Two-column chronological lap log showing all 18 race laps.
            const wope::usize total = state.lap_log.size();
            const wope::usize max_show = std::min<wope::usize>(18U, total);
            const wope::usize start_idx = total > max_show ? (total - max_show) : 0U;
            for (wope::usize i = 0U; i < max_show; ++i) {
                const auto& entry = state.lap_log[start_idx + i];
                const wope::usize col = i / 9U;
                const wope::usize row = i % 9U;
                const wope::f32 cx = 18.0F + static_cast<wope::f32>(col) * 144.0F;
                const wope::f32 ry = 68.0F + static_cast<wope::f32>(row) * 12.0F;

                renderer().draw_rect_filled(
                    {cx, ry, 138.0F, 10.0F},
                    entry.is_player ? wope::Color{24U, 44U, 58U, 255U}
                                    : ((row & 1U) == 0U ? kPanelAlt : kBgDark));
                renderer().draw_rect_filled({cx + 2.0F, ry + 2.0F, 2.0F, 6.0F},
                                            roster[entry.car_index].primary_color);

                char buf[48]{};
                std::snprintf(buf, sizeof(buf), "%02u L%u %s %s",
                              static_cast<wope::u32>(start_idx + i + 1U), entry.lap_number,
                              roster[entry.car_index].code,
                              f1_racer::format_lap_time(entry.lap_time_sec).c_str());
                wope::draw_pixel_text(renderer(), {cx + 7.0F, ry + 3.0F}, buf,
                                      entry.is_player ? kCyan : kTextWhite, 1);

                if (entry.is_overall_best) {
                    wope::draw_pixel_text(renderer(), {cx + 120.0F, ry + 3.0F}, "FL", kPurple, 1);
                } else if (entry.is_personal_best) {
                    wope::draw_pixel_text(renderer(), {cx + 120.0F, ry + 3.0F}, "PB", kGreen, 1);
                }
            }
        }

        // Bottom highlight bar (Cup Champion trophy banner or Fastest Lap).
        if (cup_active && cup_state_.completed) {
            const wope::u32 champ = cup_state_.standings[0];
            draw_panel(renderer(), {16.0F, 180.0F, 288.0F, 18.0F}, kBgDark, kGold);
            char cbuf[96]{};
            std::snprintf(cbuf, sizeof(cbuf), "%s CHAMPION: %s (%u PTS)", cup_info.name,
                          roster[champ].name, cup_state_.total_points[champ]);
            draw_centered_text(renderer(), 160.0F, 187.0F, cbuf, kGold, 1);
        } else {
            draw_panel(renderer(), {16.0F, 180.0F, 288.0F, 18.0F}, kBgDark, kPurple);
            if (state.overall_best_lap > 0.0F && state.overall_best_car < f1_racer::kCarCount) {
                char fl_buf[96]{};
                std::snprintf(fl_buf, sizeof(fl_buf), "FASTEST LAP: %s L%u %s",
                              roster[state.overall_best_car].code, state.overall_best_lap_num,
                              f1_racer::format_lap_time(state.overall_best_lap).c_str());
                draw_centered_text(renderer(), 160.0F, 187.0F, fl_buf, kPurple, 1);
            }
        }

        // Controls footer.
        const char* footer = "TAB: VIEWS  ENTER: NEXT GP  R: RETRY  C: MENU";
        if (state.is_multiplayer) {
            footer = online_.is_host() ? "TAB: LAP LOG   ENTER: REMATCH   R: LEAVE"
                                       : "TAB: LAP LOG   ENTER/R: LEAVE ROOM";
        } else if (show_cup) {
            footer = cup_state_.completed
                         ? "TAB: VIEWS  ENTER: NEXT CUP  R: REPLAY CUP"
                         : "TAB: VIEWS  ENTER: NEXT CUP RACE  C: MENU";
        }
        draw_centered_text(renderer(), 160.0F, 210.0F, footer, kGold, 1);
    }

    wope::Scene scene_{"F1Racer"};
    wope::AudioDevice audio_{};
    f1_racer::TrackData track_{};
    bool cup_mode_selected_{false};
    f1_racer::CupChampionshipState cup_state_{};

    wope::TextureHandle world_canvas_{};
    wope::TextureHandle hud_canvas_{};
    wope::TextureHandle ui_canvas_{};
    wope::TextureHandle screen_canvas_{};
    wope::TextureHandle track_tex_{};
    bool track_tex_dirty_{false};
    wope::f32 track_tex_debounce_{0.0F};
    bool has_track_tex_key_{false};
    f1_racer::CircuitId track_tex_circuit_{f1_racer::CircuitId::Monza};
    f1_racer::WeatherType track_tex_weather_{f1_racer::WeatherType::Sunshine};
    wope::TextureHandle car_sheet_tex_{};
    wope::TextureHandle cloud_shadow_tex_{};

    entt::entity state_entity_{entt::null};
    entt::entity camera_entity_{entt::null};
    entt::entity track_entity_{entt::null};
    entt::entity player_entity_{entt::null};
    std::array<entt::entity, f1_racer::kCarCount> car_entities_{
        entt::null, entt::null, entt::null, entt::null, entt::null, entt::null};

    f1_racer::CarVisualSyncSystem* visual_system_{nullptr};
    f1_racer::TrackOverlayRenderSystem* overlay_system_{nullptr};

    wope::net::WebTransport web_transport_{1U};
    f1_racer::F1Simulation f1_sim_;
    wope::net::OnlineController online_;
    wope::u32 sp_tick_{0U};
    wope::f32 engine_sfx_timer_{0.0F};
    wope::f32 flash_timer_{0.0F};
    wope::DeterministicRng weather_rng_{0xF1C4AE74ULL};
    bool has_last_weather_{false};
    f1_racer::WeatherType last_weather_{f1_racer::WeatherType::Sunshine};
    AmbientWeatherMode active_ambient_mode_{AmbientWeatherMode::Silent};
    wope::f32 thunder_timer_{0.0F};
    wope::f32 lightning_flash_timer_{0.0F};
};

int main() {
    F1RacerApp app{};
    return app.run();
}
