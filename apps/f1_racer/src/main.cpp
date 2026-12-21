#include <algorithm>
#include <array>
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

void draw_centered_text(wope::Renderer& renderer, wope::f32 cx, wope::f32 y,
                        std::string_view text, wope::Color color, wope::i32 scale = 1) {
    const wope::Vec2 sz = wope::measure_pixel_text(text, scale);
    wope::draw_pixel_text(renderer, {std::round(cx - sz.x * 0.5F), y}, text, color, scale);
}

void draw_panel(wope::Renderer& renderer, const wope::RectF& rect, wope::Color fill,
                wope::Color border) {
    renderer.draw_rect_filled(rect, fill);
    renderer.draw_rect_outline(rect, border);
}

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
          f1_sim_(scene_.world().registry(), events()) {}

protected:
    void on_init() override {
        world_canvas_ = renderer().create_render_target(
            f1_racer::kWorldCanvasWidth, f1_racer::kWorldCanvasHeight,
            wope::ScaleMode::PixelArt);
        hud_canvas_ = renderer().create_render_target(
            f1_racer::kScreenWidth, f1_racer::kHudHeight, wope::ScaleMode::PixelArt);
        screen_canvas_ = renderer().create_render_target(
            f1_racer::kScreenWidth, f1_racer::kScreenHeight, wope::ScaleMode::PixelArt);

        (void)audio_.initialize();
        events().dispatcher().sink<f1_racer::SfxEvent>().connect<&F1RacerApp::on_sfx>(this);

        const auto car_rgba = f1_racer::build_car_sheet_rgba();
        car_sheet_tex_ = renderer().create_texture_rgba(
            f1_racer::kCarSheetWidth, f1_racer::kCarSheetHeight, car_rgba.data(),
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
        world.add_system<f1_racer::CarVisualSyncSystem>(wope::ecs::SystemPhase::Update,
                                                        state_entity_, camera_entity_);
        world.add_system<wope::systems::Camera2DSystem>(wope::ecs::SystemPhase::Update);

        world.add_system<wope::systems::RenderSystem>(wope::ecs::SystemPhase::Render, renderer(),
                                                      vp);
        overlay_system_ = &world.add_system<f1_racer::TrackOverlayRenderSystem>(
            wope::ecs::SystemPhase::Render, renderer(), vp, &track_, state_entity_);

        load_circuit(f1_racer::CircuitId::Monza, f1_racer::RacePhase::CircuitSelect);
        scene_.on_load();
    }

    void on_fixed_update(wope::f32 fixed_dt) override {
        auto& reg = scene_.world().registry();
        auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);

        if (rollback_session_ != nullptr && state.is_multiplayer) {
            if (state.phase == f1_racer::RacePhase::GridCountdown ||
                state.phase == f1_racer::RacePhase::Racing ||
                state.phase == f1_racer::RacePhase::CheckeredFlag ||
                state.phase == f1_racer::RacePhase::Results) {
                if (rollback_session_->stats().frame_advantage >= 2 &&
                    (++pace_skip_counter_ % 3U) == 0U) {
                    rollback_session_->poll_network();
                } else {
                    const wope::PlayerInputFrame local_frame =
                        f1_racer::sample_local_f1_input(input());
                    (void)rollback_session_->advance_frame(local_frame);
                }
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
        poll_network_ui_commands();
        update_network_session(dt);

        status_publish_timer_ -= dt;
        if (status_publish_timer_ <= 0.0F) {
            status_publish_timer_ = 0.10F;
            publish_net_status();
        }

        if (input().is_key_pressed(wope::KeyCode::Escape)) {
            if (session_mgr_ != nullptr &&
                session_mgr_->state() != wope::net::SessionState::Idle) {
                leave_multiplayer_session();
                return;
            }
            quit();
            return;
        }

        auto& reg = scene_.world().registry();
        auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);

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
            if (session_mgr_ != nullptr &&
                session_mgr_->state() == wope::net::SessionState::Lobby) {
                const bool am_host =
                    (session_mgr_->host_peer() == web_transport_.local_peer_id());
                if (am_host) {
                    if (input().is_key_pressed(wope::KeyCode::Num1)) {
                        load_circuit(f1_racer::CircuitId::Monza,
                                     f1_racer::RacePhase::MultiplayerLobby);
                    } else if (input().is_key_pressed(wope::KeyCode::Num2)) {
                        load_circuit(f1_racer::CircuitId::Monaco,
                                     f1_racer::RacePhase::MultiplayerLobby);
                    } else if (input().is_key_pressed(wope::KeyCode::Num3)) {
                        load_circuit(f1_racer::CircuitId::Suzuka,
                                     f1_racer::RacePhase::MultiplayerLobby);
                    } else if (input().is_key_pressed(wope::KeyCode::Left) ||
                               input().is_key_pressed(wope::KeyCode::A)) {
                        const wope::u32 next_id =
                            (static_cast<wope::u32>(state.circuit_id) +
                             static_cast<wope::u32>(f1_racer::CircuitId::Count) - 1U) %
                            static_cast<wope::u32>(f1_racer::CircuitId::Count);
                        load_circuit(static_cast<f1_racer::CircuitId>(next_id),
                                     f1_racer::RacePhase::MultiplayerLobby);
                    } else if (input().is_key_pressed(wope::KeyCode::Right) ||
                               input().is_key_pressed(wope::KeyCode::D)) {
                        const wope::u32 next_id =
                            (static_cast<wope::u32>(state.circuit_id) + 1U) %
                            static_cast<wope::u32>(f1_racer::CircuitId::Count);
                        load_circuit(static_cast<f1_racer::CircuitId>(next_id),
                                     f1_racer::RacePhase::MultiplayerLobby);
                    }
                    if (confirm_pressed && session_mgr_->occupied_count() >= 1U) {
                        const wope::u64 seed = f1_racer::encode_match_seed(
                            state.circuit_id, state.rng.next_u32() ^ 0xF1C40000ULL);
                        (void)session_mgr_->start_match(seed);
                    }
                }
                if (input().is_key_pressed(wope::KeyCode::Space) ||
                    input().is_key_pressed(wope::KeyCode::Z)) {
                    const wope::u32 slot = session_mgr_->local_slot();
                    const bool cur_ready =
                        slot < wope::net::kMaxSupportedPlayers &&
                        session_mgr_->members()[slot].ready;
                    session_mgr_->set_local_ready(!cur_ready);
                    events().enqueue<f1_racer::SfxEvent>(
                        f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                }
            }
            return;
        }

        // Quick circuit selection keys 1/2/3 (single-player only).
        if (!state.is_multiplayer) {
            if (input().is_key_pressed(wope::KeyCode::Num1)) {
                load_circuit(f1_racer::CircuitId::Monza,
                             state.phase == f1_racer::RacePhase::CircuitSelect
                                 ? f1_racer::RacePhase::CircuitSelect
                                 : f1_racer::RacePhase::GridCountdown);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                return;
            }
            if (input().is_key_pressed(wope::KeyCode::Num2)) {
                load_circuit(f1_racer::CircuitId::Monaco,
                             state.phase == f1_racer::RacePhase::CircuitSelect
                                 ? f1_racer::RacePhase::CircuitSelect
                                 : f1_racer::RacePhase::GridCountdown);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                return;
            }
            if (input().is_key_pressed(wope::KeyCode::Num3)) {
                load_circuit(f1_racer::CircuitId::Suzuka,
                             state.phase == f1_racer::RacePhase::CircuitSelect
                                 ? f1_racer::RacePhase::CircuitSelect
                                 : f1_racer::RacePhase::GridCountdown);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
                return;
            }
        }

        if (state.phase == f1_racer::RacePhase::CircuitSelect) {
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
            if (action_pressed) {
                load_circuit(state.circuit_id, f1_racer::RacePhase::GridCountdown);
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            }
            return;
        }

        if (state.phase == f1_racer::RacePhase::Results) {
            if (input().is_key_pressed(wope::KeyCode::Tab) ||
                input().is_key_pressed(wope::KeyCode::Left) ||
                input().is_key_pressed(wope::KeyCode::Right) ||
                input().is_key_pressed(wope::KeyCode::A) ||
                input().is_key_pressed(wope::KeyCode::D)) {
                state.results_tab = (state.results_tab == f1_racer::ResultsTab::Leaderboard)
                                        ? f1_racer::ResultsTab::LapLog
                                        : f1_racer::ResultsTab::Leaderboard;
                events().enqueue<f1_racer::SfxEvent>(
                    f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            } else if (state.is_multiplayer) {
                if (input().is_key_pressed(wope::KeyCode::R) || confirm_pressed ||
                    input().is_key_pressed(wope::KeyCode::Space)) {
                    leave_multiplayer_session();
                }
            } else if (input().is_key_pressed(wope::KeyCode::R) ||
                       input().is_gamepad_pressed(0U, wope::GamepadButton::Back)) {
                load_circuit(state.circuit_id, f1_racer::RacePhase::GridCountdown);
            } else if (confirm_pressed || input().is_key_pressed(wope::KeyCode::Space)) {
                const wope::u32 next_id =
                    (static_cast<wope::u32>(state.circuit_id) + 1U) %
                    static_cast<wope::u32>(f1_racer::CircuitId::Count);
                load_circuit(static_cast<f1_racer::CircuitId>(next_id),
                             f1_racer::RacePhase::GridCountdown);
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
            }
            return;
        }

        if (!state.is_multiplayer &&
            (state.phase == f1_racer::RacePhase::Racing ||
             state.phase == f1_racer::RacePhase::Paused) &&
            (input().is_key_pressed(wope::KeyCode::P) || confirm_pressed)) {
            state.phase = (state.phase == f1_racer::RacePhase::Paused)
                              ? f1_racer::RacePhase::Racing
                              : f1_racer::RacePhase::Paused;
            events().enqueue<f1_racer::SfxEvent>(
                f1_racer::SfxEvent{.id = f1_racer::SfxId::MenuTick});
            return;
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
                if (p_in.throttle > 0.15F || std::abs(p_ph.forward_speed) > 20.0F) {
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
            cam.position,
            wope::Vec2{static_cast<wope::f32>(f1_racer::kScreenWidth),
                       static_cast<wope::f32>(f1_racer::kPlayfieldHeight)},
            cam.zoom);

        // Pass 1: Render track + cars + overlays onto 1:1 native pixel world canvas.
        renderer().set_render_target(world_canvas_);
        renderer().clear(track_.palette.has_water_backdrop ? track_.palette.water_a
                                                           : track_.palette.turf_a);
        scene_.world().run_phase(wope::ecs::SystemPhase::Render, 0.0F);

        // Pass 2: Render 320x20 F1 broadcast telemetry top bar.
        renderer().set_render_target(hud_canvas_);
        render_hud(reg, state);

        // Pass 3: Composite HUD + world onto 320x240 screen canvas.
        renderer().set_render_target(screen_canvas_);
        renderer().clear(kBgDark);
        renderer().draw_texture(
            hud_canvas_,
            {0.0F, 0.0F, static_cast<wope::f32>(f1_racer::kScreenWidth),
             static_cast<wope::f32>(f1_racer::kHudHeight)},
            {0.0F, 0.0F, static_cast<wope::f32>(f1_racer::kScreenWidth),
             static_cast<wope::f32>(f1_racer::kHudHeight)});
        renderer().draw_texture(
            world_canvas_, frame.canvas_src,
            {0.0F, static_cast<wope::f32>(f1_racer::kHudHeight),
             static_cast<wope::f32>(f1_racer::kScreenWidth),
             static_cast<wope::f32>(f1_racer::kPlayfieldHeight)});

        // Live overlays during active race phases.
        if (state.phase == f1_racer::RacePhase::Racing ||
            state.phase == f1_racer::RacePhase::GridCountdown ||
            state.phase == f1_racer::RacePhase::CheckeredFlag) {
            if (state.show_minimap) {
                render_minimap(reg);
            }
            if (state.show_lap_feed && !state.lap_log.empty()) {
                render_lap_feed(state);
            }
            if (state.player_banner_timer > 0.0F && !state.player_banner_text.empty()) {
                render_player_banner(state);
            }
            if (state.is_multiplayer && rollback_session_ != nullptr) {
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
        } else if (f1_sim_.go_flash_remaining() > 0.0F &&
                   state.phase == f1_racer::RacePhase::Racing) {
            render_start_lights(0U, true);
        } else if (state.phase == f1_racer::RacePhase::Paused) {
            render_paused_overlay();
        } else if (state.phase == f1_racer::RacePhase::CheckeredFlag) {
            draw_panel(renderer(), {76.0F, 92.0F, 168.0F, 36.0F}, kPanelBg, kGold);
            draw_centered_text(renderer(), 160.0F, 100.0F, "CHECKERED FLAG!", kGold, 2);
            draw_centered_text(renderer(), 160.0F, 117.0F, "FINALIZING STANDINGS...", kTextWhite,
                               1);
        } else if (state.phase == f1_racer::RacePhase::Results) {
            render_results_screen(reg, state);
        }

        // Pass 4: Present letterboxed 320x240 native canvas to window.
        renderer().set_render_target({});
        renderer().clear(kBgDark);
        const wope::RectF dst = wope::compute_letterboxed_frame(
            renderer().output_size(),
            {static_cast<wope::f32>(f1_racer::kScreenWidth),
             static_cast<wope::f32>(f1_racer::kScreenHeight)},
            false);
        renderer().draw_texture(
            screen_canvas_,
            {0.0F, 0.0F, static_cast<wope::f32>(f1_racer::kScreenWidth),
             static_cast<wope::f32>(f1_racer::kScreenHeight)},
            dst);
    }

    void on_shutdown() override {
        rollback_session_.reset();
        session_mgr_.reset();
        events().dispatcher().sink<f1_racer::SfxEvent>().disconnect(this);
        audio_.shutdown();
        scene_.on_unload();
        renderer().destroy_texture(track_tex_);
        renderer().destroy_texture(car_sheet_tex_);
        renderer().destroy_texture(world_canvas_);
        renderer().destroy_texture(hud_canvas_);
        renderer().destroy_texture(screen_canvas_);
        track_tex_ = {};
        car_sheet_tex_ = {};
        world_canvas_ = {};
        hud_canvas_ = {};
        screen_canvas_ = {};
    }

private:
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
        }
    }

    void spawn_track_and_cars(f1_racer::CircuitId circuit_id,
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

        renderer().destroy_texture(track_tex_);
        track_tex_ = {};

        track_ = f1_racer::build_track(circuit_id);
        const auto track_rgba = f1_racer::build_track_texture_rgba(track_);
        track_tex_ = renderer().create_texture_rgba(f1_racer::kTrackWidth, f1_racer::kTrackHeight,
                                                    track_rgba.data(),
                                                    wope::TextureAlphaMode::Opaque);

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

        // Track background entity.
        track_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(track_entity_, "TrackSurface");
        reg.emplace<wope::components::TransformComponent>(track_entity_);
        reg.emplace<wope::components::SpriteComponent>(
            track_entity_,
            wope::components::SpriteComponent{
                .texture = track_tex_,
                .source_rect = {0.0F, 0.0F, static_cast<wope::f32>(f1_racer::kTrackWidth),
                                static_cast<wope::f32>(f1_racer::kTrackHeight)},
                .size = {static_cast<wope::f32>(f1_racer::kTrackWidth),
                         static_cast<wope::f32>(f1_racer::kTrackHeight)},
                .origin = {0.0F, 0.0F},
                .sort_layer = -100,
                .visible = true,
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
        sync_once.update(reg, 0.0F);
        f1_racer::sort_race_standings(reg, state);

        if (reg.valid(camera_entity_)) {
            auto& follow = reg.get<wope::components::CameraFollow2DComponent>(camera_entity_);
            follow.target = player_entity_;
            follow.snap_next_frame = true;
            follow.target_look_offset = {0.0F, 0.0F};
            wope::systems::Camera2DSystem cam_once{};
            cam_once.update(reg, 0.0F);
        }

        wope::Log::write(wope::LogLevel::Info, "F1Racer",
                         std::string("LOADED CIRCUIT: ") + track_.name);
    }

    void load_circuit(f1_racer::CircuitId circuit_id, f1_racer::RacePhase start_phase) {
        rollback_session_.reset();
        mp_race_started_ = false;
        sp_tick_ = 0U;
        pace_skip_counter_ = 0U;
        spawn_track_and_cars(circuit_id, start_phase, false, 1U, f1_racer::kPlayerStartSlot, 0ULL);
    }

    void start_multiplayer_race(f1_racer::CircuitId circuit_id,
                                wope::u64 match_seed,
                                const wope::net::RollbackConfig& rb_cfg) {
        rollback_session_.reset();
        sp_tick_ = 0U;
        pace_skip_counter_ = 0U;
        spawn_track_and_cars(circuit_id, f1_racer::RacePhase::GridCountdown, true,
                             rb_cfg.player_count, rb_cfg.local_player_index, match_seed);
        rollback_session_ =
            std::make_unique<wope::net::RollbackSession>(f1_sim_, web_transport_, rb_cfg);
        wope::Log::write(wope::LogLevel::Info, "F1Net",
                         "STARTED MP ROLLBACK RACE P" +
                             std::to_string(rb_cfg.local_player_index + 1U) + "/" +
                             std::to_string(rb_cfg.player_count));
    }

    void leave_multiplayer_session() {
        if (session_mgr_ != nullptr) {
            session_mgr_->leave_room();
        }
        rollback_session_.reset();
        session_mgr_.reset();
        mp_race_started_ = false;
        load_circuit(track_.id, f1_racer::RacePhase::CircuitSelect);
    }

    void poll_network_ui_commands() {
        ui_cmds_.clear();
        web_transport_.poll_ui_commands(ui_cmds_);
        if (ui_cmds_.empty()) {
            return;
        }

        auto& reg = scene_.world().registry();
        auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);

        const wope::net::SessionConfig sess_cfg{
            .max_players = f1_racer::kCarCount,
            .input_delay = 2U,
            .max_rollback_frames = 12U,
            .checksum_interval = 30U,
            .heartbeat_interval_s = 0.5F,
            .disconnect_timeout_s = 8.0F,
        };

        for (const auto& cmd : ui_cmds_) {
            switch (cmd.type) {
                case wope::net::WebNetCommandType::HostRoom: {
                    if (cmd.local_peer != wope::net::kInvalidPeerId) {
                        web_transport_.set_local_peer_id(cmd.local_peer);
                    }
                    rollback_session_.reset();
                    mp_race_started_ = false;
                    session_mgr_ =
                        std::make_unique<wope::net::SessionManager>(web_transport_, sess_cfg);
                    if (session_mgr_->create_room(cmd.room_code)) {
                        load_circuit(track_.id, f1_racer::RacePhase::MultiplayerLobby);
                    } else {
                        session_mgr_.reset();
                        wope::Log::write(wope::LogLevel::Warn, "F1Net",
                                         "FAILED TO CREATE ROOM: " + cmd.room_code);
                    }
                    break;
                }
                case wope::net::WebNetCommandType::JoinRoom: {
                    if (cmd.local_peer != wope::net::kInvalidPeerId) {
                        web_transport_.set_local_peer_id(cmd.local_peer);
                    }
                    rollback_session_.reset();
                    mp_race_started_ = false;
                    session_mgr_ =
                        std::make_unique<wope::net::SessionManager>(web_transport_, sess_cfg);
                    if (session_mgr_->join_room(cmd.host_peer, cmd.room_code)) {
                        load_circuit(track_.id, f1_racer::RacePhase::MultiplayerLobby);
                    } else {
                        session_mgr_.reset();
                        wope::Log::write(wope::LogLevel::Warn, "F1Net",
                                         "FAILED TO JOIN ROOM: " + cmd.room_code);
                    }
                    break;
                }
                case wope::net::WebNetCommandType::SetReady:
                    if (session_mgr_ != nullptr) {
                        session_mgr_->set_local_ready(cmd.arg_bool);
                    }
                    break;
                case wope::net::WebNetCommandType::SelectCircuit:
                    if (session_mgr_ != nullptr &&
                        session_mgr_->state() == wope::net::SessionState::Lobby &&
                        session_mgr_->host_peer() == web_transport_.local_peer_id() &&
                        cmd.arg_u32 < static_cast<wope::u32>(f1_racer::CircuitId::Count)) {
                        load_circuit(static_cast<f1_racer::CircuitId>(cmd.arg_u32),
                                     f1_racer::RacePhase::MultiplayerLobby);
                    }
                    break;
                case wope::net::WebNetCommandType::StartMatch:
                    if (session_mgr_ != nullptr &&
                        session_mgr_->state() == wope::net::SessionState::Lobby &&
                        session_mgr_->host_peer() == web_transport_.local_peer_id() &&
                        session_mgr_->occupied_count() >= 1U) {
                        const wope::u64 seed = f1_racer::encode_match_seed(
                            state.circuit_id, state.rng.next_u32() ^ 0xF1C40000ULL);
                        (void)session_mgr_->start_match(seed);
                    }
                    break;
                case wope::net::WebNetCommandType::LeaveRoom:
                    leave_multiplayer_session();
                    break;
                case wope::net::WebNetCommandType::None:
                    break;
            }
        }
        publish_net_status();
    }

    void update_network_session(wope::f32 dt) {
        if (session_mgr_ == nullptr) {
            return;
        }
        session_mgr_->update(dt);
        if (session_mgr_->state() == wope::net::SessionState::InGame && !mp_race_started_) {
            mp_race_started_ = true;
            const wope::u64 seed = session_mgr_->match_seed();
            const f1_racer::CircuitId cid = f1_racer::decode_match_circuit(seed);
            const wope::net::RollbackConfig rb_cfg = session_mgr_->build_rollback_config();
            start_multiplayer_race(cid, seed, rb_cfg);
            publish_net_status();
        } else if (session_mgr_->state() == wope::net::SessionState::Disconnected) {
            leave_multiplayer_session();
            auto& reg = scene_.world().registry();
            auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);
            state.player_banner_text = "DISCONNECTED FROM ROOM";
            state.player_banner_timer = 3.0F;
            state.player_banner_color = kF1Red;
            publish_net_status();
        }
    }

    [[nodiscard]] static std::string sanitize_room_code(const std::array<char, 4>& code) {
        std::string out;
        out.reserve(4U);
        for (char c : code) {
            if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
                out.push_back(c);
            } else if (c >= 'a' && c <= 'z') {
                out.push_back(static_cast<char>(c - ('a' - 'A')));
            } else {
                out.push_back('?');
            }
        }
        return out;
    }

    void publish_net_status() {
        const auto& reg = scene_.world().registry();
        const auto& state = reg.get<f1_racer::RaceStateComponent>(state_entity_);

        const unsigned sess_state =
            session_mgr_ != nullptr ? static_cast<unsigned>(session_mgr_->state()) : 0U;
        const bool is_host =
            session_mgr_ != nullptr &&
            session_mgr_->host_peer() == web_transport_.local_peer_id();
        const std::string room_str =
            session_mgr_ != nullptr ? sanitize_room_code(session_mgr_->room_code()) : std::string{};
        const wope::u32 local_slot =
            session_mgr_ != nullptr ? session_mgr_->local_slot() : state.local_car_index;
        const wope::u32 occupied =
            session_mgr_ != nullptr ? session_mgr_->occupied_count() : 0U;
        const bool all_ready = session_mgr_ != nullptr && session_mgr_->all_ready();

        wope::u32 max_rtt = 0U;
        std::string members_json = "[";
        if (session_mgr_ != nullptr) {
            const auto& members = session_mgr_->members();
            for (wope::u32 i = 0U; i < wope::net::kMaxSupportedPlayers; ++i) {
                const auto& m = members[i];
                if (i > 0U) {
                    members_json.push_back(',');
                }
                if (m.occupied && m.peer_id != web_transport_.local_peer_id()) {
                    max_rtt = std::max(max_rtt, web_transport_.peer_rtt_ms(m.peer_id));
                }
                char mbuf[128]{};
                std::snprintf(mbuf, sizeof(mbuf),
                              "{\"slot\":%u,\"peerId\":%u,\"occupied\":%s,\"ready\":%s,\"isHost\":%s}",
                              i, m.peer_id, m.occupied ? "true" : "false",
                              m.ready ? "true" : "false", m.is_host ? "true" : "false");
                members_json += mbuf;
            }
        }
        members_json.push_back(']');

        const wope::u32 current_tick =
            rollback_session_ != nullptr ? rollback_session_->stats().current_tick : sp_tick_;
        const wope::u32 rollback_count =
            rollback_session_ != nullptr ? rollback_session_->stats().rollback_count : 0U;
        const wope::u32 desync_count =
            rollback_session_ != nullptr ? rollback_session_->stats().desync_count : 0U;
        const wope::u32 stall_frames =
            rollback_session_ != nullptr ? rollback_session_->stats().stall_frames : 0U;

        std::string json;
        json.reserve(512U);
        char head[320]{};
        std::snprintf(
            head, sizeof(head),
            "{\"phase\":%u,\"sessionState\":%u,\"isHost\":%s,\"roomCode\":\"%s\","
            "\"circuitId\":%u,\"localSlot\":%u,\"occupiedCount\":%u,\"allReady\":%s,",
            static_cast<unsigned>(state.phase), sess_state, is_host ? "true" : "false",
            room_str.c_str(), static_cast<unsigned>(state.circuit_id), local_slot, occupied,
            all_ready ? "true" : "false");
        json += head;
        json += "\"members\":";
        json += members_json;

        char tail[160]{};
        std::snprintf(
            tail, sizeof(tail),
            ",\"rttMs\":%u,\"currentTick\":%u,\"rollbackCount\":%u,"
            "\"desyncCount\":%u,\"stallFrames\":%u}",
            max_rtt, current_tick, rollback_count, desync_count, stall_frames);
        json += tail;

        web_transport_.publish_status_json(json);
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
        std::snprintf(lap_buf, sizeof(lap_buf), "LAP %u/%u", disp_lap, state.total_laps);
        wope::draw_pixel_text(renderer(), {34.0F, 7.0F}, lap_buf, kTextWhite, 1);

        // Live lap timer.
        const std::string curr_str = f1_racer::format_lap_time(timing.current_lap_time);
        wope::draw_pixel_text(renderer(), {69.0F, 7.0F}, curr_str, kGold, 1);

        // Personal best.
        wope::draw_pixel_text(renderer(), {105.0F, 7.0F}, "PB", kGreen, 1);
        wope::draw_pixel_text(renderer(), {115.0F, 7.0F},
                              f1_racer::format_lap_time(timing.best_lap_time), kTextWhite, 1);

        // Overall fastest lap.
        wope::draw_pixel_text(renderer(), {152.0F, 7.0F}, "FL", kPurple, 1);
        wope::draw_pixel_text(renderer(), {162.0F, 7.0F},
                              f1_racer::format_lap_time(state.overall_best_lap), kTextWhite, 1);

        // Speedometer.
        char spd_buf[16]{};
        std::snprintf(spd_buf, sizeof(spd_buf), "%3dKMH", f1_racer::speed_to_kmh(phys.forward_speed));
        wope::draw_pixel_text(renderer(), {202.0F, 7.0F}, spd_buf, kCyan, 1);

        // ERS energy gauge.
        wope::draw_pixel_text(renderer(), {236.0F, 7.0F}, "ERS",
                              phys.ers_active ? kGold : kTextMuted, 1);
        renderer().draw_rect_filled({252.0F, 6.0F, 62.0F, 7.0F}, {30U, 36U, 46U, 255U});
        const wope::f32 fill_w = std::round(std::clamp(phys.ers_energy, 0.0F, 1.0F) * 60.0F);
        if (fill_w > 0.0F) {
            renderer().draw_rect_filled({253.0F, 7.0F, fill_w, 5.0F},
                                        phys.ers_active ? kGold : kCyan);
        }
        renderer().draw_rect_outline({252.0F, 6.0F, 62.0F, 7.0F}, kPanelBorder);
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

    void render_circuit_select(const f1_racer::RaceStateComponent& state) {
        draw_panel(renderer(), {34.0F, 48.0F, 252.0F, 148.0F}, kPanelBg, kF1Red);
        renderer().draw_rect_filled({35.0F, 49.0F, 250.0F, 20.0F}, kF1Red);
        draw_centered_text(renderer(), 160.0F, 54.0F, "WOPE F1 GRAND PRIX", kTextWhite, 2);

        const std::array<const char*, 3> names = {"MONZA", "MONACO", "SUZUKA"};
        for (wope::u32 i = 0U; i < 3U; ++i) {
            const bool sel = (static_cast<wope::u32>(state.circuit_id) == i);
            const wope::f32 cx = 48.0F + static_cast<wope::f32>(i) * 76.0F;
            draw_panel(renderer(), {cx, 80.0F, 68.0F, 24.0F}, sel ? kPanelAlt : kBgDark,
                       sel ? kGold : kPanelBorder);
            char label[16]{};
            std::snprintf(label, sizeof(label), "%u %s", i + 1U, names[i]);
            draw_centered_text(renderer(), cx + 34.0F, 89.0F, label, sel ? kGold : kTextMuted, 1);
        }

        draw_centered_text(renderer(), 160.0F, 114.0F, track_.name, kTextWhite, 1);
        draw_centered_text(renderer(), 160.0F, 124.0F, track_.subtitle, kTextMuted, 1);
        draw_centered_text(renderer(), 160.0F, 138.0F, "3 LAPS   6 DRIVERS   STARTING P4", kCyan,
                           1);
        draw_centered_text(renderer(), 160.0F, 152.0F,
                           "WASD/ARROWS: DRIVE   SHIFT: ERS   M: MAP", kTextMuted, 1);
        draw_centered_text(renderer(), 160.0F, 170.0F, "PRESS SPACE OR ENTER TO RACE", kGold, 1);
    }

    void render_paused_overlay() {
        draw_panel(renderer(), {96.0F, 88.0F, 128.0F, 60.0F}, kPanelBg, kGold);
        draw_centered_text(renderer(), 160.0F, 98.0F, "PAUSED", kGold, 2);
        draw_centered_text(renderer(), 160.0F, 118.0F, "P / ENTER: RESUME", kTextWhite, 1);
        draw_centered_text(renderer(), 160.0F, 130.0F, "R: RESTART   1-3: TRACK", kTextMuted, 1);
    }

    void render_net_telemetry(const f1_racer::RaceStateComponent& state) {
        if (rollback_session_ == nullptr) {
            return;
        }
        wope::u32 max_rtt = 0U;
        if (session_mgr_ != nullptr) {
            for (const auto& m : session_mgr_->members()) {
                if (m.occupied && m.peer_id != web_transport_.local_peer_id()) {
                    max_rtt = std::max(max_rtt, web_transport_.peer_rtt_ms(m.peer_id));
                }
            }
        }
        const auto& stats = rollback_session_->stats();
        char net_buf[48]{};
        std::snprintf(net_buf, sizeof(net_buf), "NET %uMS RB:%u D:%u", max_rtt,
                      stats.rollback_count, stats.desync_count);
        const wope::Vec2 sz = wope::measure_pixel_text(net_buf, 1);
        draw_panel(renderer(), {4.0F, 24.0F, sz.x + 8.0F, 11.0F}, {14U, 18U, 24U, 255U},
                   stats.desync_count > 0U ? kF1Red : kCyan);
        wope::draw_pixel_text(renderer(), {8.0F, 27.0F}, net_buf,
                              stats.desync_count > 0U ? kF1Red : kCyan, 1);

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

        const bool has_mgr = (session_mgr_ != nullptr);
        const bool is_host =
            has_mgr && (session_mgr_->host_peer() == web_transport_.local_peer_id());
        const std::string room_str =
            has_mgr ? sanitize_room_code(session_mgr_->room_code()) : std::string("----");

        const char* status_lbl = "IDLE";
        if (has_mgr) {
            switch (session_mgr_->state()) {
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

        char track_buf[64]{};
        std::snprintf(track_buf, sizeof(track_buf), "TRACK: %s", track_.short_name);
        draw_centered_text(renderer(), 160.0F, 70.0F, track_buf, kCyan, 1);

        const auto& roster = f1_racer::get_driver_roster();
        const wope::u32 local_slot = has_mgr ? session_mgr_->local_slot() : 0U;
        for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
            const wope::f32 ry = 84.0F + static_cast<wope::f32>(i) * 16.0F;
            const bool occupied = has_mgr && session_mgr_->members()[i].occupied;
            const bool ready = occupied && session_mgr_->members()[i].ready;
            const bool member_host = occupied && session_mgr_->members()[i].is_host;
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

        const char* hint = is_host ? "1-3: TRACK   SPACE: READY   ENTER: START"
                                   : "SPACE: READY   ESC: LEAVE";
        draw_centered_text(renderer(), 160.0F, 190.0F, hint, kGold, 1);
        (void)state;
    }

    void render_results_screen(const entt::registry& reg,
                               const f1_racer::RaceStateComponent& state) {
        draw_panel(renderer(), {10.0F, 24.0F, 300.0F, 206.0F}, kPanelBg, kPanelBorder);
        renderer().draw_rect_filled({11.0F, 25.0F, 298.0F, 18.0F}, kF1Red);

        const char* title = (state.results_tab == f1_racer::ResultsTab::Leaderboard)
                                ? "RACE CLASSIFICATION"
                                : "COMPLETE LAP LOG";
        wope::draw_pixel_text(renderer(), {18.0F, 31.0F}, title, kTextWhite, 1);
        wope::draw_pixel_text(renderer(), {228.0F, 31.0F}, track_.short_name, kGold, 1);

        // Tab indicator pills.
        const bool lb_active = (state.results_tab == f1_racer::ResultsTab::Leaderboard);
        draw_panel(renderer(), {16.0F, 48.0F, 86.0F, 13.0F}, lb_active ? kPanelAlt : kBgDark,
                   lb_active ? kGold : kPanelBorder);
        draw_centered_text(renderer(), 59.0F, 52.0F, "LEADERBOARD", lb_active ? kGold : kTextMuted,
                           1);

        draw_panel(renderer(), {108.0F, 48.0F, 68.0F, 13.0F}, !lb_active ? kPanelAlt : kBgDark,
                   !lb_active ? kGold : kPanelBorder);
        draw_centered_text(renderer(), 142.0F, 52.0F, "LAP LOG", !lb_active ? kGold : kTextMuted,
                           1);

        char laps_tag[32]{};
        std::snprintf(laps_tag, sizeof(laps_tag), "%u LAPS LOGGED",
                      static_cast<wope::u32>(state.lap_log.size()));
        wope::draw_pixel_text(renderer(), {232.0F, 52.0F}, laps_tag, kTextMuted, 1);

        const auto& roster = f1_racer::get_driver_roster();

        if (lb_active) {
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

        // Fastest lap footer bar.
        draw_panel(renderer(), {16.0F, 180.0F, 288.0F, 18.0F}, kBgDark, kPurple);
        if (state.overall_best_lap > 0.0F && state.overall_best_car < f1_racer::kCarCount) {
            char fl_buf[96]{};
            std::snprintf(fl_buf, sizeof(fl_buf), "FASTEST LAP: %s L%u %s",
                          roster[state.overall_best_car].code, state.overall_best_lap_num,
                          f1_racer::format_lap_time(state.overall_best_lap).c_str());
            draw_centered_text(renderer(), 160.0F, 187.0F, fl_buf, kPurple, 1);
        }

        // Controls footer.
        const char* footer = state.is_multiplayer
                                 ? "TAB: LAP LOG   ENTER/R: LEAVE ROOM"
                                 : "TAB: LAP LOG   ENTER: NEXT GP   R: RETRY   1-3: TRACK";
        draw_centered_text(renderer(), 160.0F, 210.0F, footer, kGold, 1);
    }

    wope::Scene scene_{"F1Racer"};
    wope::AudioDevice audio_{};
    f1_racer::TrackData track_{};

    wope::TextureHandle world_canvas_{};
    wope::TextureHandle hud_canvas_{};
    wope::TextureHandle screen_canvas_{};
    wope::TextureHandle track_tex_{};
    wope::TextureHandle car_sheet_tex_{};

    entt::entity state_entity_{entt::null};
    entt::entity camera_entity_{entt::null};
    entt::entity track_entity_{entt::null};
    entt::entity player_entity_{entt::null};
    std::array<entt::entity, f1_racer::kCarCount> car_entities_{
        entt::null, entt::null, entt::null, entt::null, entt::null, entt::null};

    f1_racer::TrackOverlayRenderSystem* overlay_system_{nullptr};

    wope::net::WebTransport web_transport_{1U};
    std::unique_ptr<wope::net::SessionManager> session_mgr_{};
    std::unique_ptr<wope::net::RollbackSession> rollback_session_{};
    f1_racer::F1Simulation f1_sim_;
    std::vector<wope::net::WebNetCommand> ui_cmds_{};
    bool mp_race_started_{false};
    wope::u32 sp_tick_{0U};
    wope::f32 status_publish_timer_{0.0F};
    wope::u32 pace_skip_counter_{0U};
    wope::f32 engine_sfx_timer_{0.0F};
};

int main() {
    F1RacerApp app{};
    return app.run();
}
