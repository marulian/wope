#include <algorithm>
#include <array>
#include <cmath>

#include "cs_art.hpp"
#include "cs_render.hpp"
#include "cs_simulation.hpp"
#include "cs_types.hpp"
#include "wope/wope.hpp"

namespace {

constexpr wope::Color kClearDark{12U, 10U, 18U, 255U};
constexpr wope::Color kLetterboxDark{8U, 6U, 12U, 255U};

}  // namespace

class CrimsonSurvivorApp final : public wope::Application {
public:
    CrimsonSurvivorApp()
        : wope::Application(wope::ApplicationConfig{
              .title = "WOPE - Crimson Survivor (WASD Move, Space Dash, 1-3 Upgrade, P Pause, M Mute)",
              .width = crimson_survivor::kScreenWidth * crimson_survivor::kWindowScale,
              .height = crimson_survivor::kScreenHeight * crimson_survivor::kWindowScale,
              .logical_width = 0U,
              .logical_height = 0U,
              .integer_scale = false,
              .vsync = true,
              .resizable = true,
              .fixed_timestep = 1.0F / 60.0F,
          }),
          sim_(scene_.world().registry(), events()) {}

protected:
    void on_init() override {
        (void)canvases_.initialize(
            renderer(),
            wope::PixelCanvasStackConfig{
                .world_width = crimson_survivor::kWorldCanvasWidth,
                .world_height = crimson_survivor::kWorldCanvasHeight,
                .hud_width = crimson_survivor::kScreenWidth,
                .hud_height = crimson_survivor::kHudHeight,
                .ui_width = crimson_survivor::kScreenWidth,
                .ui_height = crimson_survivor::kScreenHeight,
                .screen_width = crimson_survivor::kScreenWidth,
                .screen_height = crimson_survivor::kScreenHeight,
            });

        (void)audio_.initialize();
        audio_.set_ambient_noise(wope::AmbientNoiseParams::overcast_wind(0.028F));
        events().dispatcher().sink<crimson_survivor::SfxEvent>().connect<&CrimsonSurvivorApp::on_sfx>(
            this);

        // Build procedural cutout pixel-art atlases.
        const auto tileset_rgba = crimson_survivor::build_tileset_rgba();
        textures_.tileset = renderer().create_texture_rgba(
            crimson_survivor::kTilesetWidth, crimson_survivor::kTilesetHeight, tileset_rgba.data(),
            wope::TextureAlphaMode::Opaque);

        const auto hero_rgba = crimson_survivor::build_hero_sheet_rgba();
        textures_.heroes = renderer().create_texture_rgba(
            crimson_survivor::kHeroSheetWidth, crimson_survivor::kHeroSheetHeight, hero_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto enemy_rgba = crimson_survivor::build_enemy_sheet_rgba();
        textures_.enemies = renderer().create_texture_rgba(
            crimson_survivor::kEnemySheetWidth, crimson_survivor::kEnemySheetHeight,
            enemy_rgba.data(), wope::TextureAlphaMode::Cutout);

        const auto boss_rgba = crimson_survivor::build_boss_sheet_rgba();
        textures_.bosses = renderer().create_texture_rgba(
            crimson_survivor::kBossSheetWidth, crimson_survivor::kBossSheetHeight, boss_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto props_rgba = crimson_survivor::build_props_sheet_rgba();
        textures_.props = renderer().create_texture_rgba(
            crimson_survivor::kPropSheetWidth, crimson_survivor::kPropSheetHeight, props_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto icons_rgba = crimson_survivor::build_icon_sheet_rgba();
        textures_.icons = renderer().create_texture_rgba(
            crimson_survivor::kIconSheetWidth, crimson_survivor::kIconSheetHeight, icons_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto cloud_rgba = wope::fx::build_cloud_shadow_rgba(
            128U, 72U, 1.0F, wope::Color{12U, 10U, 20U, 255U});
        cloud_shadow_tex_ =
            renderer().create_texture_rgba(128U, 72U, cloud_rgba.data(), wope::TextureAlphaMode::Cutout);

        sim_.set_textures(textures_);

        auto& world = scene_.world();
        auto& reg = world.registry();

        // Primary follow camera clamped to the 1280x1280 gothic courtyard.
        camera_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(camera_entity_, "MainCamera");
        reg.emplace<wope::components::TransformComponent>(camera_entity_);
        reg.emplace<wope::components::CameraComponent>(
            camera_entity_,
            wope::components::CameraComponent{
                .projection = wope::components::ProjectionType::Orthographic,
                .zoom = crimson_survivor::kDefaultCameraZoom,
                .min_zoom = crimson_survivor::kMinCameraZoom,
                .max_zoom = crimson_survivor::kMaxCameraZoom,
                .is_primary = true,
            });
        reg.emplace<wope::components::CameraFollow2DComponent>(
            camera_entity_,
            wope::components::CameraFollow2DComponent{
                .target = entt::null,
                .target_center_offset = {8.0F, 8.0F},
                .viewport_size = {static_cast<wope::f32>(crimson_survivor::kScreenWidth),
                                  static_cast<wope::f32>(crimson_survivor::kPlayfieldHeight)},
                .world_bounds = {0.0F, 0.0F, crimson_survivor::kArenaWidthF,
                                 crimson_survivor::kArenaHeightF},
                .follow_smoothing = 10.5F,
                .look_smoothing = 6.0F,
                .clamp_to_bounds = true,
                .snap_next_frame = true,
                .active = true,
            });

        // Register ECS update & render systems.
        world.add_system<wope::systems::SpriteAnimationSystem>(wope::ecs::SystemPhase::Update);
        world.add_system<wope::systems::Camera2DSystem>(wope::ecs::SystemPhase::Update);

        const wope::Vec2 vp{static_cast<wope::f32>(crimson_survivor::kScreenWidth),
                            static_cast<wope::f32>(crimson_survivor::kPlayfieldHeight)};
        auto& render_sys =
            world.add_system<wope::systems::RenderSystem>(wope::ecs::SystemPhase::Render,
                                                          renderer(), vp, 1.0F);
        fx_render_sys_ = &world.add_system<crimson_survivor::WorldFxRenderSystem>(
            wope::ecs::SystemPhase::Render, renderer(), sim_, textures_, cloud_shadow_tex_);
        render_sys.set_overlay_after_layer(
            -1, [this](entt::registry& registry, const wope::components::WorldCanvasFrame& frame) {
                if (fx_render_sys_ != nullptr) {
                    fx_render_sys_->render_ground(registry, frame);
                }
            });

        sim_.initialize_world(wope::make_runtime_seed(0xC81509ULL));
    }

    void on_update(wope::f32 dt) override {
        ui_clock_sec_ += dt;
        if (fx_render_sys_ != nullptr) {
            fx_render_sys_->set_clock(ui_clock_sec_);
        }

        const auto& inp = input();

        // Global toggles (Mute, Debug Overlay, Camera Zoom).
        if (inp.is_key_pressed(wope::KeyCode::M)) {
            audio_.set_muted(!audio_.is_muted());
        }
        if (inp.is_key_pressed(wope::KeyCode::B) || inp.is_key_pressed(wope::KeyCode::F1)) {
            debug_overlay_ = !debug_overlay_;
            if (fx_render_sys_ != nullptr) {
                fx_render_sys_->set_debug_overlay(debug_overlay_);
            }
        }
        if (camera_entity_ != entt::null && scene_.world().registry().valid(camera_entity_)) {
            auto& cam = scene_.world().registry().get<wope::components::CameraComponent>(
                camera_entity_);
            (void)wope::systems::apply_camera_zoom_input(
                inp, cam, crimson_survivor::kDefaultCameraZoom, 0.125F, 0.08F);
        }

        auto& gs = sim_.state();

        // Detect phase transitions (including transitions triggered during on_fixed_update)
        // and apply a brief input debounce so holding/pressing Dash never auto-confirms a modal.
        if (gs.phase != last_phase_) {
            if (gs.phase == crimson_survivor::GamePhase::LevelUp ||
                gs.phase == crimson_survivor::GamePhase::Victory ||
                gs.phase == crimson_survivor::GamePhase::GameOver) {
                modal_lock_.lock(0.25F);
            }
            if (gs.phase != crimson_survivor::GamePhase::Playing) {
                queued_dash_ = false;
            }
            last_phase_ = gs.phase;
        }
        modal_lock_.update(dt);
        const bool modal_ready = modal_lock_.ready();
        const wope::MenuNavState nav = wope::sample_menu_input(inp, 0U);

        switch (gs.phase) {
            case crimson_survivor::GamePhase::Title: {
                constexpr wope::u32 kHeroCount =
                    static_cast<wope::u32>(crimson_survivor::HeroId::Count);
                wope::u32 cur = static_cast<wope::u32>(gs.selected_hero);
                if (nav.left) {
                    cur = (cur + kHeroCount - 1U) % kHeroCount;
                    gs.selected_hero = static_cast<crimson_survivor::HeroId>(cur);
                    play_ui_tick();
                } else if (nav.right) {
                    cur = (cur + 1U) % kHeroCount;
                    gs.selected_hero = static_cast<crimson_survivor::HeroId>(cur);
                    play_ui_tick();
                } else if (inp.is_key_pressed(wope::KeyCode::Num1)) {
                    gs.selected_hero = crimson_survivor::HeroId::Hunter;
                    play_ui_tick();
                } else if (inp.is_key_pressed(wope::KeyCode::Num2)) {
                    gs.selected_hero = crimson_survivor::HeroId::Arcanist;
                    play_ui_tick();
                } else if (inp.is_key_pressed(wope::KeyCode::Num3)) {
                    gs.selected_hero = crimson_survivor::HeroId::Paladin;
                    play_ui_tick();
                }
                if (nav.confirm) {
                    queued_dash_ = false;
                    modal_lock_.clear();
                    sim_.start_new_run(gs.selected_hero, wope::make_runtime_seed(0xC81509ULL));
                    last_phase_ = sim_.state().phase;
                    play_ui_tick(1.35F);
                }
                break;
            }

            case crimson_survivor::GamePhase::Playing: {
                if (nav.pause) {
                    queued_dash_ = false;
                    sim_.toggle_pause();
                    last_phase_ = sim_.state().phase;
                    play_ui_tick(0.85F);
                } else if (inp.is_key_pressed(wope::KeyCode::R)) {
                    queued_dash_ = false;
                    modal_lock_.clear();
                    sim_.start_new_run(gs.selected_hero, wope::make_runtime_seed(0xC81509ULL));
                    last_phase_ = sim_.state().phase;
                } else if (inp.is_key_pressed(wope::KeyCode::Space) ||
                           inp.is_key_pressed(wope::KeyCode::LeftShift) ||
                           inp.is_key_pressed(wope::KeyCode::RightShift) ||
                           inp.is_key_pressed(wope::KeyCode::Z) ||
                           inp.is_gamepad_pressed(0U, wope::GamepadButton::South)) {
                    queued_dash_ = true;
                }
                break;
            }

            case crimson_survivor::GamePhase::LevelUp: {
                if (gs.choice_count > 0U && modal_ready) {
                    if (nav.up || nav.left) {
                        gs.selected_choice =
                            (gs.selected_choice + gs.choice_count - 1U) % gs.choice_count;
                        play_ui_tick();
                    } else if (nav.down || nav.right) {
                        gs.selected_choice = (gs.selected_choice + 1U) % gs.choice_count;
                        play_ui_tick();
                    }
                    if (inp.is_key_pressed(wope::KeyCode::Num1) && gs.choice_count >= 1U) {
                        (void)sim_.select_upgrade(0U);
                        last_phase_ = sim_.state().phase;
                    } else if (inp.is_key_pressed(wope::KeyCode::Num2) && gs.choice_count >= 2U) {
                        (void)sim_.select_upgrade(1U);
                        last_phase_ = sim_.state().phase;
                    } else if (inp.is_key_pressed(wope::KeyCode::Num3) && gs.choice_count >= 3U) {
                        (void)sim_.select_upgrade(2U);
                        last_phase_ = sim_.state().phase;
                    } else if (nav.confirm) {
                        (void)sim_.select_upgrade(gs.selected_choice);
                        last_phase_ = sim_.state().phase;
                    }
                }
                break;
            }

            case crimson_survivor::GamePhase::Paused: {
                if (nav.pause) {
                    sim_.toggle_pause();
                    last_phase_ = sim_.state().phase;
                    play_ui_tick(1.15F);
                } else if (inp.is_key_pressed(wope::KeyCode::R)) {
                    queued_dash_ = false;
                    modal_lock_.clear();
                    sim_.start_new_run(gs.selected_hero, wope::make_runtime_seed(0xC81509ULL));
                    last_phase_ = sim_.state().phase;
                } else if (inp.is_key_pressed(wope::KeyCode::Q)) {
                    queued_dash_ = false;
                    modal_lock_.clear();
                    sim_.set_phase(crimson_survivor::GamePhase::Title);
                    last_phase_ = sim_.state().phase;
                }
                break;
            }

            case crimson_survivor::GamePhase::Victory:
            case crimson_survivor::GamePhase::GameOver: {
                if (!modal_ready) {
                    break;
                }
                if (nav.confirm || inp.is_key_pressed(wope::KeyCode::R)) {
                    queued_dash_ = false;
                    modal_lock_.clear();
                    sim_.start_new_run(gs.selected_hero, wope::make_runtime_seed(0xC81509ULL));
                    last_phase_ = sim_.state().phase;
                } else if (nav.cancel || inp.is_key_pressed(wope::KeyCode::Q)) {
                    queued_dash_ = false;
                    modal_lock_.clear();
                    sim_.set_phase(crimson_survivor::GamePhase::Title);
                    last_phase_ = sim_.state().phase;
                }
                break;
            }
        }

        // Advance visual animation & smooth camera follow.
        if (gs.phase == crimson_survivor::GamePhase::Playing ||
            gs.phase == crimson_survivor::GamePhase::Title) {
            scene_.world().run_phase(wope::ecs::SystemPhase::Update, dt);
        }
        events().flush();
    }

    void on_fixed_update(wope::f32 fixed_dt) override {
        crimson_survivor::PlayerInputState pin{};
        const auto& inp = input();

        wope::Vec2 move{0.0F, 0.0F};
        if (inp.is_key_down(wope::KeyCode::Left) || inp.is_key_down(wope::KeyCode::A) ||
            inp.is_gamepad_down(0U, wope::GamepadButton::DPadLeft)) {
            move.x -= 1.0F;
        }
        if (inp.is_key_down(wope::KeyCode::Right) || inp.is_key_down(wope::KeyCode::D) ||
            inp.is_gamepad_down(0U, wope::GamepadButton::DPadRight)) {
            move.x += 1.0F;
        }
        if (inp.is_key_down(wope::KeyCode::Up) || inp.is_key_down(wope::KeyCode::W) ||
            inp.is_gamepad_down(0U, wope::GamepadButton::DPadUp)) {
            move.y -= 1.0F;
        }
        if (inp.is_key_down(wope::KeyCode::Down) || inp.is_key_down(wope::KeyCode::S) ||
            inp.is_gamepad_down(0U, wope::GamepadButton::DPadDown)) {
            move.y += 1.0F;
        }
        const wope::Vec2 stick = inp.gamepad_left_stick(0U, 0.22F);
        if (std::abs(stick.x) > 0.01F || std::abs(stick.y) > 0.01F) {
            move = stick;
        }

        pin.move_dir = move;
        pin.dash_pressed = queued_dash_;
        queued_dash_ = false;

        sim_.step(pin, fixed_dt);
        events().flush();
    }

    void on_render() override {
        auto& r = renderer();
        auto& reg = scene_.world().registry();

        const wope::Vec2 vp{static_cast<wope::f32>(crimson_survivor::kScreenWidth),
                            static_cast<wope::f32>(crimson_survivor::kPlayfieldHeight)};
        const auto cam = wope::components::resolve_primary_camera(reg);
        const auto frame = wope::components::compute_world_canvas_frame(cam.position, vp, cam.zoom);

        // Pass 1: Unified 1:1 native pixel-grid world canvas.
        if (canvases_.begin_world(r, kClearDark)) {
            scene_.world().run_phase(wope::ecs::SystemPhase::Render, time().delta_seconds);
        }

        // Pass 2: Top HUD telemetry bar (XP bar, weapons, clock, kills, HP).
        if (canvases_.begin_hud(r, kClearDark)) {
            crimson_survivor::render_hud_bar(r, sim_, textures_, audio_.is_muted());
        }

        // Pass 3: Full-screen cutout pixel UI (flashes, boss bar, modals, title, summary).
        if (canvases_.begin_ui(r, wope::Color{0U, 0U, 0U, 0U})) {
            crimson_survivor::render_ui_overlays(r, sim_, textures_, ui_clock_sec_, debug_overlay_);
        }

        // Pass 4: Composite world + HUD + cutout UI onto native 320x240 screen target.
        if (canvases_.begin_screen(r, kClearDark)) {
            canvases_.blit_world(
                r, frame.canvas_src,
                wope::RectF{0.0F, static_cast<wope::f32>(crimson_survivor::kHudHeight),
                            static_cast<wope::f32>(crimson_survivor::kScreenWidth),
                            static_cast<wope::f32>(crimson_survivor::kPlayfieldHeight)});
            canvases_.blit_hud(
                r, wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(crimson_survivor::kScreenWidth),
                               static_cast<wope::f32>(crimson_survivor::kHudHeight)});
            canvases_.blit_ui(
                r, wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(crimson_survivor::kScreenWidth),
                               static_cast<wope::f32>(crimson_survivor::kScreenHeight)});
        }

        // Pass 5: Letterbox present to window.
        canvases_.present_letterboxed(r, kLetterboxDark, false);
    }

    void on_shutdown() override {
        auto& r = renderer();
        r.destroy_texture(textures_.tileset);
        r.destroy_texture(textures_.heroes);
        r.destroy_texture(textures_.enemies);
        r.destroy_texture(textures_.bosses);
        r.destroy_texture(textures_.props);
        r.destroy_texture(textures_.icons);
        r.destroy_texture(cloud_shadow_tex_);
        canvases_.shutdown(r);
        audio_.shutdown();
    }

private:
    void play_ui_tick(wope::f32 pitch = 1.0F) {
        audio_.play_tone(wope::ToneParams{
            .freq_start_hz = 520.0F * pitch,
            .freq_end_hz = 680.0F * pitch,
            .duration_sec = 0.045F,
            .volume = 0.14F,
            .waveform = wope::SynthWaveform::Square,
        });
    }

    void on_sfx(const crimson_survivor::SfxEvent& ev) {
        using crimson_survivor::SfxKind;
        using wope::SynthWaveform;
        using wope::ToneParams;
        const wope::f32 p = std::clamp(ev.pitch_scale, 0.5F, 2.0F);
        switch (ev.kind) {
            case SfxKind::WhipSlash: {
                static constexpr std::array<ToneParams, 2> kSeq{{
                    {460.0F, 130.0F, 0.085F, 0.15F, SynthWaveform::Noise, 0.00F},
                    {320.0F, 140.0F, 0.075F, 0.12F, SynthWaveform::Square, 0.00F},
                }};
                audio_.play_sequence(kSeq, p);
                break;
            }
            case SfxKind::MagicCast:
                audio_.play_tone({.freq_start_hz = 640.0F * p,
                                  .freq_end_hz = 980.0F * p,
                                  .duration_sec = 0.065F,
                                  .volume = 0.11F,
                                  .waveform = SynthWaveform::Triangle});
                break;
            case SfxKind::KnifeThrow:
                audio_.play_tone({.freq_start_hz = 1100.0F * p,
                                  .freq_end_hz = 420.0F * p,
                                  .duration_sec = 0.045F,
                                  .volume = 0.09F,
                                  .waveform = SynthWaveform::Noise});
                break;
            case SfxKind::GarlicPulse:
                audio_.play_tone({.freq_start_hz = 180.0F * p,
                                  .freq_end_hz = 120.0F * p,
                                  .duration_sec = 0.09F,
                                  .volume = 0.11F,
                                  .waveform = SynthWaveform::Triangle});
                break;
            case SfxKind::LightningStrike: {
                static constexpr std::array<ToneParams, 2> kSeq{{
                    {880.0F, 110.0F, 0.18F, 0.20F, SynthWaveform::Noise, 0.00F},
                    {520.0F, 140.0F, 0.12F, 0.14F, SynthWaveform::Square, 0.00F},
                }};
                audio_.play_sequence(kSeq, p);
                break;
            }
            case SfxKind::EnemyHit:
                audio_.play_tone({.freq_start_hz = 260.0F * p,
                                  .freq_end_hz = 160.0F * p,
                                  .duration_sec = 0.035F,
                                  .volume = 0.08F,
                                  .waveform = SynthWaveform::Square});
                break;
            case SfxKind::EnemyDie:
                audio_.play_tone({.freq_start_hz = 220.0F * p,
                                  .freq_end_hz = 82.0F * p,
                                  .duration_sec = 0.09F,
                                  .volume = 0.13F,
                                  .waveform = SynthWaveform::Noise});
                break;
            case SfxKind::XpPickup:
                audio_.play_tone({.freq_start_hz = 580.0F * p,
                                  .freq_end_hz = 820.0F * p,
                                  .duration_sec = 0.055F,
                                  .volume = 0.12F,
                                  .waveform = SynthWaveform::Triangle});
                break;
            case SfxKind::LevelUp: {
                static constexpr std::array<ToneParams, 4> kSeq{{
                    {523.25F, 523.25F, 0.09F, 0.18F, SynthWaveform::Square, 0.00F},
                    {659.25F, 659.25F, 0.09F, 0.18F, SynthWaveform::Square, 0.08F},
                    {783.99F, 783.99F, 0.09F, 0.18F, SynthWaveform::Square, 0.16F},
                    {1046.5F, 1046.5F, 0.22F, 0.20F, SynthWaveform::Square, 0.24F},
                }};
                audio_.play_sequence(kSeq);
                break;
            }
            case SfxKind::UpgradePick: {
                static constexpr std::array<ToneParams, 2> kSeq{{
                    {659.25F, 880.0F, 0.08F, 0.16F, SynthWaveform::Square, 0.00F},
                    {880.0F, 1174.6F, 0.12F, 0.16F, SynthWaveform::Triangle, 0.07F},
                }};
                audio_.play_sequence(kSeq);
                break;
            }
            case SfxKind::Evolution: {
                static constexpr std::array<ToneParams, 5> kSeq{{
                    {440.0F, 440.0F, 0.09F, 0.20F, SynthWaveform::Square, 0.00F},
                    {554.37F, 554.37F, 0.09F, 0.20F, SynthWaveform::Square, 0.08F},
                    {659.25F, 659.25F, 0.09F, 0.20F, SynthWaveform::Square, 0.16F},
                    {880.0F, 880.0F, 0.12F, 0.22F, SynthWaveform::Square, 0.24F},
                    {1108.7F, 1318.5F, 0.30F, 0.22F, SynthWaveform::Square, 0.34F},
                }};
                audio_.play_sequence(kSeq);
                break;
            }
            case SfxKind::PlayerHurt: {
                static constexpr std::array<ToneParams, 2> kSeq{{
                    {190.0F, 75.0F, 0.16F, 0.22F, SynthWaveform::Square, 0.00F},
                    {260.0F, 95.0F, 0.14F, 0.16F, SynthWaveform::Noise, 0.00F},
                }};
                audio_.play_sequence(kSeq);
                break;
            }
            case SfxKind::Dash:
                audio_.play_tone({360.0F, 740.0F, 0.09F, 0.13F, SynthWaveform::Noise, 0.00F});
                break;
            case SfxKind::TorchBreak:
                audio_.play_tone({340.0F, 150.0F, 0.10F, 0.14F, SynthWaveform::Noise, 0.00F});
                break;
            case SfxKind::PickupHeal: {
                static constexpr std::array<ToneParams, 2> kSeq{{
                    {523.25F, 659.25F, 0.08F, 0.16F, SynthWaveform::Triangle, 0.00F},
                    {659.25F, 783.99F, 0.12F, 0.16F, SynthWaveform::Triangle, 0.08F},
                }};
                audio_.play_sequence(kSeq);
                break;
            }
            case SfxKind::PickupMagnet:
                audio_.play_tone({320.0F, 1240.0F, 0.22F, 0.16F, SynthWaveform::Triangle, 0.00F});
                break;
            case SfxKind::RosaryBlast: {
                static constexpr std::array<ToneParams, 2> kSeq{{
                    {880.0F, 220.0F, 0.30F, 0.22F, SynthWaveform::Noise, 0.00F},
                    {1046.5F, 523.25F, 0.26F, 0.18F, SynthWaveform::Square, 0.04F},
                }};
                audio_.play_sequence(kSeq);
                break;
            }
            case SfxKind::ChestOpen: {
                static constexpr std::array<ToneParams, 4> kSeq{{
                    {587.33F, 587.33F, 0.09F, 0.18F, SynthWaveform::Square, 0.00F},
                    {739.99F, 739.99F, 0.09F, 0.18F, SynthWaveform::Square, 0.09F},
                    {880.0F, 880.0F, 0.09F, 0.18F, SynthWaveform::Square, 0.18F},
                    {1174.6F, 1174.6F, 0.25F, 0.20F, SynthWaveform::Square, 0.27F},
                }};
                audio_.play_sequence(kSeq);
                break;
            }
            case SfxKind::BossWarning: {
                static constexpr std::array<ToneParams, 2> kSeq{{
                    {146.8F, 110.0F, 0.34F, 0.24F, SynthWaveform::Square, 0.00F},
                    {138.6F, 98.0F, 0.42F, 0.24F, SynthWaveform::Square, 0.32F},
                }};
                audio_.play_sequence(kSeq, p);
                break;
            }
            case SfxKind::BossPhaseShift: {
                static constexpr std::array<ToneParams, 2> kSeq{{
                    {180.0F, 420.0F, 0.24F, 0.22F, SynthWaveform::Square, 0.00F},
                    {520.0F, 120.0F, 0.26F, 0.18F, SynthWaveform::Noise, 0.12F},
                }};
                audio_.play_sequence(kSeq, p);
                break;
            }
            case SfxKind::BossDash:
                audio_.play_tone({310.0F, 95.0F, 0.16F, 0.20F, SynthWaveform::Noise, 0.00F});
                break;
            case SfxKind::Victory: {
                static constexpr std::array<ToneParams, 6> kSeq{{
                    {523.25F, 523.25F, 0.11F, 0.20F, SynthWaveform::Square, 0.00F},
                    {659.25F, 659.25F, 0.11F, 0.20F, SynthWaveform::Square, 0.11F},
                    {783.99F, 783.99F, 0.11F, 0.20F, SynthWaveform::Square, 0.22F},
                    {1046.5F, 1046.5F, 0.16F, 0.22F, SynthWaveform::Square, 0.33F},
                    {783.99F, 783.99F, 0.10F, 0.18F, SynthWaveform::Square, 0.50F},
                    {1046.5F, 1046.5F, 0.42F, 0.24F, SynthWaveform::Square, 0.62F},
                }};
                audio_.play_sequence(kSeq);
                break;
            }
            case SfxKind::GameOver: {
                static constexpr std::array<ToneParams, 3> kSeq{{
                    {392.0F, 349.2F, 0.18F, 0.20F, SynthWaveform::Square, 0.00F},
                    {329.6F, 293.7F, 0.20F, 0.20F, SynthWaveform::Square, 0.19F},
                    {261.6F, 146.8F, 0.45F, 0.22F, SynthWaveform::Triangle, 0.40F},
                }};
                audio_.play_sequence(kSeq);
                break;
            }
            case SfxKind::PropBreak: {
                static constexpr std::array<ToneParams, 2> kSeq{{
                    {300.0F, 125.0F, 0.095F, 0.14F, SynthWaveform::Noise, 0.00F},
                    {210.0F, 95.0F, 0.075F, 0.10F, SynthWaveform::Square, 0.015F},
                }};
                audio_.play_sequence(kSeq, p);
                break;
            }
            case SfxKind::BarrelExplode: {
                static constexpr std::array<ToneParams, 3> kSeq{{
                    {195.0F, 48.0F, 0.26F, 0.24F, SynthWaveform::Noise, 0.00F},
                    {140.0F, 52.0F, 0.22F, 0.20F, SynthWaveform::Square, 0.00F},
                    {420.0F, 110.0F, 0.14F, 0.14F, SynthWaveform::Noise, 0.04F},
                }};
                audio_.play_sequence(kSeq, p);
                break;
            }
        }
    }

    wope::Scene scene_{"CrimsonSurvivor"};
    crimson_survivor::CrimsonSimulation sim_;
    wope::PixelCanvasStack canvases_{};
    wope::AudioDevice audio_{};
    crimson_survivor::SpriteAtlasHandles textures_{};
    wope::TextureHandle cloud_shadow_tex_{};
    entt::entity camera_entity_{entt::null};
    crimson_survivor::WorldFxRenderSystem* fx_render_sys_{nullptr};
    wope::f32 ui_clock_sec_{0.0F};
    wope::ModalInputLock modal_lock_{};
    crimson_survivor::GamePhase last_phase_{crimson_survivor::GamePhase::Title};
    bool debug_overlay_{false};
    bool queued_dash_{false};
};

int main(int /*argc*/, char* /*argv*/[]) {
    CrimsonSurvivorApp app{};
    return app.run();
}
