#include <algorithm>
#include <cmath>
#include <memory>

#include "fpc_audio.hpp"
#include "fpc_components.hpp"
#include "fpc_render.hpp"
#include "fpc_simulation.hpp"
#include "fpc_types.hpp"
#include "wope/wope.hpp"

namespace {

using florida_phone_call::FpcAudio;
using florida_phone_call::FpcInputState;
using florida_phone_call::FpcRenderConfig;
using florida_phone_call::FpcRenderer;
using florida_phone_call::FpcSfxId;
using florida_phone_call::FpcSimulation;
using florida_phone_call::GameState;
using florida_phone_call::PositionComponent;

constexpr wope::u64 kDefaultSeedSalt = 0xF1081DA1987ULL;
constexpr wope::f32 kTriggerThreshold = 0.35F;

}  // namespace

class FloridaPhoneCallApp final : public wope::Application {
public:
    FloridaPhoneCallApp()
        : wope::Application(wope::ApplicationConfig{
              .title = "WOPE - Florida Phone Call (WASD Move, Mouse Aim, LMB/Space Attack, "
                       "RMB/E Swap, G/Q Frag, R Restart)",
              .width = florida_phone_call::kScreenWidth * florida_phone_call::kWindowScale,
              .height = florida_phone_call::kScreenHeight * florida_phone_call::kWindowScale,
              .logical_width = 0U,
              .logical_height = 0U,
              .integer_scale = false,
              .vsync = true,
              .resizable = true,
              .fixed_timestep = florida_phone_call::kFixedDt,
          }) {}

protected:
    void on_init() override {
        (void)fpc_renderer_.initialize(renderer());
        (void)audio_.initialize();

        fpc_audio_ = std::make_unique<FpcAudio>(audio_);
        fpc_audio_->attach_events(sim_.events());

        sim_.return_to_title();
        last_state_ = sim_.game_state();
        scene_.world().registry().clear();
    }

    void on_update(wope::f32 dt) override {
        ui_clock_sec_ += dt;
        const auto& inp = input();

        // Global toggles (Audio Mute, Debug/FPS Overlay, Frame Pacing, Camera Zoom).
        if (inp.is_key_pressed(wope::KeyCode::M)) {
            audio_.set_muted(!audio_.is_muted());
        }
        if (inp.is_key_pressed(wope::KeyCode::B) || inp.is_key_pressed(wope::KeyCode::F1)) {
            debug_overlay_ = !debug_overlay_;
        }
        if (inp.is_key_pressed(wope::KeyCode::F7)) {
            (void)cycle_frame_pacing_preset();
        }
        update_camera_zoom(inp);

        // Track mouse cursor movement to toggle seamlessly between mouse and stick/keyboard aim.
        if (inp.has_mouse_position()) {
            const wope::Vec2 mpos = inp.mouse_position();
            if (!has_last_mouse_pos_) {
                last_mouse_output_pos_ = mpos;
                has_last_mouse_pos_ = true;
            } else if (wope::distance_sq(mpos, last_mouse_output_pos_) > 1.0F ||
                       inp.is_mouse_down(wope::MouseButton::Left) ||
                       inp.is_mouse_down(wope::MouseButton::Right) ||
                       inp.is_mouse_down(wope::MouseButton::Middle)) {
                using_mouse_aim_ = true;
                last_mouse_output_pos_ = mpos;
            }
        }

        // Detect state transitions that happened during fixed simulation ticks and guard modal
        // screens briefly so held attack clicks never accidentally skip briefings or scorecards.
        const GameState state = sim_.game_state();
        if (state != last_state_) {
            if (state == GameState::PhoneBriefing || state == GameState::StageClear ||
                state == GameState::Dead || state == GameState::Victory) {
                modal_lock_.lock(0.22F);
            }
            last_state_ = state;
        }
        modal_lock_.update(dt);

        const bool modal_ready = modal_lock_.ready();
        const wope::MenuNavState nav = wope::sample_menu_input(inp, 0U);
        const bool confirm_click = inp.is_mouse_pressed(wope::MouseButton::Left);
        const bool confirm_any = nav.confirm || confirm_click ||
                                 inp.is_gamepad_pressed(0U, wope::GamepadButton::Start);
        const bool cancel_any = nav.cancel;
        const bool restart_key = inp.is_key_pressed(wope::KeyCode::R) ||
                                 inp.is_gamepad_pressed(0U, wope::GamepadButton::Back);

        switch (state) {
            case GameState::Title: {
                if (confirm_any) {
                    modal_lock_.lock(0.22F);
                    sim_.start_new_game(wope::make_runtime_seed(kDefaultSeedSalt));
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->reset_music_clock();
                        fpc_audio_->play_sfx(FpcSfxId::PhonePickup);
                    }
                    last_state_ = sim_.game_state();
                }
                break;
            }

            case GameState::PhoneBriefing: {
                if (modal_ready && confirm_any) {
                    modal_lock_.clear();
                    suppress_attack_until_release_ = true;
                    sim_.begin_playing_from_briefing();
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::PhonePickup, 1.12F);
                    }
                    last_state_ = sim_.game_state();
                } else if (modal_ready && cancel_any) {
                    modal_lock_.clear();
                    sim_.return_to_title();
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::MenuBlip, 0.85F);
                    }
                    last_state_ = sim_.game_state();
                }
                break;
            }

            case GameState::Playing: {
                if (nav.pause) {
                    sim_.toggle_pause();
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::MenuBlip, 0.88F);
                    }
                    last_state_ = sim_.game_state();
                } else if (restart_key) {
                    sim_.restart_current_level(false);
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::MenuBlip, 1.18F);
                    }
                    last_state_ = sim_.game_state();
                }
                break;
            }

            case GameState::Paused: {
                if (nav.pause) {
                    suppress_attack_until_release_ = true;
                    sim_.toggle_pause();
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::MenuBlip, 1.12F);
                    }
                    last_state_ = sim_.game_state();
                } else if (restart_key) {
                    sim_.restart_current_level(false);
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::MenuBlip, 1.18F);
                    }
                    last_state_ = sim_.game_state();
                } else if (inp.is_key_pressed(wope::KeyCode::Q)) {
                    sim_.return_to_title();
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::MenuBlip, 0.82F);
                    }
                    last_state_ = sim_.game_state();
                }
                break;
            }

            case GameState::Dead: {
                // Instant zero-latency R restart (Hotline Miami signature feel), plus debounced
                // Space/Enter/Click retry so a stray shot on death doesn't dismiss the screen.
                if (restart_key || (modal_ready && confirm_any)) {
                    modal_lock_.clear();
                    if (!restart_key) {
                        suppress_attack_until_release_ = true;
                    }
                    sim_.restart_current_level(false);
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::MenuBlip, 1.20F);
                    }
                    last_state_ = sim_.game_state();
                } else if (modal_ready && cancel_any) {
                    modal_lock_.clear();
                    sim_.return_to_title();
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::MenuBlip, 0.82F);
                    }
                    last_state_ = sim_.game_state();
                }
                break;
            }

            case GameState::StageClear: {
                if (modal_ready && confirm_any) {
                    modal_lock_.lock(0.22F);
                    sim_.advance_to_next_level();
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::PhonePickup);
                    }
                    last_state_ = sim_.game_state();
                } else if (modal_ready && restart_key) {
                    modal_lock_.clear();
                    sim_.restart_current_level(false);
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::MenuBlip, 1.12F);
                    }
                    last_state_ = sim_.game_state();
                }
                break;
            }

            case GameState::Victory: {
                if (modal_ready && (confirm_any || restart_key)) {
                    modal_lock_.lock(0.22F);
                    sim_.start_new_game(wope::make_runtime_seed(kDefaultSeedSalt));
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->reset_music_clock();
                        fpc_audio_->play_sfx(FpcSfxId::PhonePickup);
                    }
                    last_state_ = sim_.game_state();
                } else if (modal_ready && cancel_any) {
                    modal_lock_.clear();
                    sim_.return_to_title();
                    if (fpc_audio_ != nullptr) {
                        fpc_audio_->play_sfx(FpcSfxId::MenuBlip, 0.85F);
                    }
                    last_state_ = sim_.game_state();
                }
                break;
            }
        }

        // Drive procedural dark-synthwave bass pulse & incoming phone ring audio.
        if (fpc_audio_ != nullptr) {
            const auto hud = sim_.hud_snapshot();
            fpc_audio_->update_music(dt, hud.game_state, hud.boss.active, hud.combo_count);
        }
    }

    void on_fixed_update(wope::f32 fixed_dt) override {
        if (sim_.game_state() != GameState::Playing) {
            sim_.step(FpcInputState{}, fixed_dt);
            prev_rt_down_ = false;
            return;
        }

        const auto& inp = input();
        FpcInputState fpc_in{};

        // 1. Movement: WASD / Arrow Keys / Gamepad D-Pad / Gamepad Left Stick.
        wope::Vec2 move{0.0F, 0.0F};
        if (inp.is_key_down(wope::KeyCode::A) || inp.is_key_down(wope::KeyCode::Left) ||
            inp.is_gamepad_down(0U, wope::GamepadButton::DPadLeft)) {
            move.x -= 1.0F;
        }
        if (inp.is_key_down(wope::KeyCode::D) || inp.is_key_down(wope::KeyCode::Right) ||
            inp.is_gamepad_down(0U, wope::GamepadButton::DPadRight)) {
            move.x += 1.0F;
        }
        if (inp.is_key_down(wope::KeyCode::W) || inp.is_key_down(wope::KeyCode::Up) ||
            inp.is_gamepad_down(0U, wope::GamepadButton::DPadUp)) {
            move.y -= 1.0F;
        }
        if (inp.is_key_down(wope::KeyCode::S) || inp.is_key_down(wope::KeyCode::Down) ||
            inp.is_gamepad_down(0U, wope::GamepadButton::DPadDown)) {
            move.y += 1.0F;
        }
        const wope::Vec2 lstick = inp.gamepad_left_stick(0U, 0.20F);
        if (wope::length_sq(lstick) > 0.01F) {
            move = lstick;
        }
        if (wope::length_sq(move) > 1.0F) {
            move = wope::normalized(move);
        }
        fpc_in.move_dir = move;

        // 2. Aiming: Mouse cursor mapped through PixelCanvasStack + camera -> world space,
        //    with seamless fallback to Gamepad Right Stick or movement direction!
        const wope::Vec2 rstick = inp.gamepad_right_stick(0U, 0.22F);
        if (wope::length_sq(rstick) > 0.04F) {
            using_mouse_aim_ = false;
            last_aim_dir_ = wope::normalized(rstick);
        }

        if (using_mouse_aim_ && inp.has_mouse_position()) {
            const wope::Vec2 world_aim = map_mouse_to_world(inp.mouse_position());
            fpc_in.aim_world_pos = world_aim;
            fpc_in.has_aim_world_pos = true;

            wope::Vec2 player_pos{0.0F, 0.0F};
            const auto& reg = sim_.registry();
            if (sim_.player_entity() != entt::null && reg.valid(sim_.player_entity()) &&
                reg.all_of<PositionComponent>(sim_.player_entity())) {
                player_pos = reg.get<PositionComponent>(sim_.player_entity()).pos;
            }
            const wope::Vec2 delta = world_aim - player_pos;
            if (wope::length_sq(delta) > 1.0F) {
                last_aim_dir_ = wope::normalized(delta);
            }
            fpc_in.aim_dir = last_aim_dir_;
        } else {
            if (wope::length_sq(rstick) <= 0.04F && wope::length_sq(move) > 0.01F) {
                last_aim_dir_ = wope::normalized(move);
            }
            fpc_in.aim_dir = last_aim_dir_;
            fpc_in.has_aim_world_pos = false;
        }

        // 3. Attack / Shoot / Bat Swing: LMB / Space / Z / K / Gamepad RT / Gamepad South.
        const bool rt_down = inp.gamepad_trigger(0U, true, 0.10F) >= kTriggerThreshold;
        const bool rt_pressed = rt_down && !prev_rt_down_;
        prev_rt_down_ = rt_down;

        bool raw_attack_held = inp.is_mouse_down(wope::MouseButton::Left) ||
                               inp.is_key_down(wope::KeyCode::Space) ||
                               inp.is_key_down(wope::KeyCode::Z) ||
                               inp.is_key_down(wope::KeyCode::K) ||
                               inp.is_gamepad_down(0U, wope::GamepadButton::South) || rt_down;
        bool raw_attack_pressed = inp.is_mouse_pressed_fixed(wope::MouseButton::Left) ||
                                  inp.is_key_pressed_fixed(wope::KeyCode::Space) ||
                                  inp.is_key_pressed_fixed(wope::KeyCode::Z) ||
                                  inp.is_key_pressed_fixed(wope::KeyCode::K) ||
                                  inp.is_gamepad_pressed_fixed(0U, wope::GamepadButton::South) ||
                                  rt_pressed;
        if (suppress_attack_until_release_) {
            if (!raw_attack_held) {
                suppress_attack_until_release_ = false;
            } else {
                raw_attack_held = false;
                raw_attack_pressed = false;
            }
        }
        fpc_in.attack_held = raw_attack_held;
        fpc_in.attack_pressed = raw_attack_pressed;

        // 4. Pickup / Swap / Throw Weapon: RMB / E / F / X / Gamepad West.
        fpc_in.pickup_or_throw_pressed =
            inp.is_mouse_pressed_fixed(wope::MouseButton::Right) ||
            inp.is_key_pressed_fixed(wope::KeyCode::E) ||
            inp.is_key_pressed_fixed(wope::KeyCode::F) ||
            inp.is_key_pressed_fixed(wope::KeyCode::X) ||
            inp.is_gamepad_pressed_fixed(0U, wope::GamepadButton::West);

        // 5. Throw Grenade: G / Q / Middle Mouse / Shift / Gamepad RB.
        fpc_in.grenade_pressed =
            inp.is_key_pressed_fixed(wope::KeyCode::G) ||
            inp.is_key_pressed_fixed(wope::KeyCode::Q) ||
            inp.is_mouse_pressed_fixed(wope::MouseButton::Middle) ||
            inp.is_key_pressed_fixed(wope::KeyCode::LeftShift) ||
            inp.is_key_pressed_fixed(wope::KeyCode::RightShift) ||
            inp.is_gamepad_pressed_fixed(0U, wope::GamepadButton::RightShoulder);

        // 6. Kick Door / Interact: E / F / RMB / Gamepad West (plus automatic walk-into in sim).
        fpc_in.interact_pressed =
            inp.is_key_pressed_fixed(wope::KeyCode::E) ||
            inp.is_key_pressed_fixed(wope::KeyCode::F) ||
            inp.is_mouse_pressed_fixed(wope::MouseButton::Right) ||
            inp.is_gamepad_pressed_fixed(0U, wope::GamepadButton::West);

        // 7. Lock-On Target toggle: Tab / C / LeftCtrl / Gamepad LB.
        fpc_in.lock_on_pressed =
            inp.is_key_pressed_fixed(wope::KeyCode::Tab) ||
            inp.is_key_pressed_fixed(wope::KeyCode::C) ||
            inp.is_key_pressed_fixed(wope::KeyCode::LeftCtrl) ||
            inp.is_gamepad_pressed_fixed(0U, wope::GamepadButton::LeftShoulder);

        sim_.step(fpc_in, fixed_dt);
    }

    void on_render() override {
        const FpcRenderConfig cfg{
            .camera_zoom = camera_zoom_,
            .debug_overlay = debug_overlay_,
            .muted = audio_.is_muted(),
            .fps = time().fps,
            .pacing_label = wope::frame_pacing_short_label(frame_pacing_preset()),
        };
        fpc_renderer_.render_frame(renderer(), sim_, ui_clock_sec_, cfg);
    }

    void on_shutdown() override {
        if (fpc_audio_ != nullptr) {
            fpc_audio_->detach_events(sim_.events());
            fpc_audio_.reset();
        }
        fpc_renderer_.shutdown(renderer());
        audio_.shutdown();
    }

private:
    void update_camera_zoom(const wope::Input& inp) noexcept {
        constexpr wope::f32 kKeyStep = 0.125F;
        constexpr wope::f32 kWheelStep = 0.08F;

        if (inp.is_key_pressed(wope::KeyCode::Equals) ||
            inp.is_key_pressed(wope::KeyCode::KpPlus)) {
            camera_zoom_ += kKeyStep;
        }
        if (inp.is_key_pressed(wope::KeyCode::Minus) ||
            inp.is_key_pressed(wope::KeyCode::KpMinus)) {
            camera_zoom_ -= kKeyStep;
        }
        if (inp.is_key_pressed(wope::KeyCode::Num0)) {
            camera_zoom_ = florida_phone_call::kDefaultCameraZoom;
        }
        const wope::f32 wheel = inp.scroll_delta();
        if (std::abs(wheel) > 0.001F) {
            camera_zoom_ += wheel * kWheelStep;
        }
        camera_zoom_ = std::clamp(camera_zoom_, florida_phone_call::kMinCameraZoom,
                                  florida_phone_call::kMaxCameraZoom);
    }

    [[nodiscard]] wope::Vec2 map_mouse_to_world(wope::Vec2 mouse_output_pos) noexcept {
        const wope::Vec2 screen_pos = fpc_renderer_.canvases().map_output_to_screen(
            mouse_output_pos, renderer().output_size(), false, true);

        const wope::f32 playfield_u =
            screen_pos.x / static_cast<wope::f32>(florida_phone_call::kScreenWidth);
        const wope::f32 playfield_v =
            (screen_pos.y - static_cast<wope::f32>(florida_phone_call::kHudHeight)) /
            static_cast<wope::f32>(florida_phone_call::kPlayfieldHeight);

        const wope::Vec2 viewport{static_cast<wope::f32>(florida_phone_call::kScreenWidth),
                                  static_cast<wope::f32>(florida_phone_call::kPlayfieldHeight)};
        const wope::Vec2 cam_pos = sim_.camera_position() + sim_.camera_shake_offset();
        const auto frame =
            wope::components::compute_world_canvas_frame(cam_pos, viewport, camera_zoom_);

        return wope::Vec2{
            frame.world_origin.x + frame.canvas_src.x + playfield_u * frame.canvas_src.w,
            frame.world_origin.y + frame.canvas_src.y + playfield_v * frame.canvas_src.h,
        };
    }

    wope::Scene scene_{"FloridaPhoneCall"};
    FpcSimulation sim_{};
    FpcRenderer fpc_renderer_{};
    wope::AudioDevice audio_{};
    std::unique_ptr<FpcAudio> fpc_audio_{};

    wope::f32 ui_clock_sec_{0.0F};
    wope::f32 camera_zoom_{florida_phone_call::kDefaultCameraZoom};
    wope::ModalInputLock modal_lock_{};
    GameState last_state_{GameState::Title};
    bool debug_overlay_{false};

    bool using_mouse_aim_{false};
    wope::Vec2 last_mouse_output_pos_{0.0F, 0.0F};
    bool has_last_mouse_pos_{false};
    wope::Vec2 last_aim_dir_{1.0F, 0.0F};
    bool prev_rt_down_{false};
    bool suppress_attack_until_release_{false};
};

int main(int /*argc*/, char* /*argv*/[]) {
    FloridaPhoneCallApp app{};
    return app.run();
}
