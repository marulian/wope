#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>

#include "mgs_art.hpp"
#include "mgs_components.hpp"
#include "mgs_stages.hpp"
#include "mgs_systems.hpp"
#include "mgs_types.hpp"
#include "wope/wope.hpp"

class MetalGearApp final : public wope::Application {
public:
    MetalGearApp()
        : wope::Application(wope::ApplicationConfig{
              .title = "WOPE - Metal Gear GB (WASD Move, Space Act, C Crawl, Q Peek, E Box, Tab Wpn, M Radar)",
              .width = metal_gear::kScreenWidth * metal_gear::kWindowScale,
              .height = metal_gear::kScreenHeight * metal_gear::kWindowScale,
              .logical_width = 0U,
              .logical_height = 0U,
              .integer_scale = false,
              .vsync = true,
              .resizable = true,
              .fixed_timestep = 1.0F / 60.0F,
          }) {}

protected:
    void on_init() override {
        world_canvas_ = renderer().create_render_target(
            metal_gear::kWorldCanvasWidth, metal_gear::kWorldCanvasHeight,
            wope::ScaleMode::PixelArt);
        hud_canvas_ = renderer().create_render_target(
            metal_gear::kScreenWidth, metal_gear::kHudHeight, wope::ScaleMode::PixelArt);
        screen_canvas_ = renderer().create_render_target(
            metal_gear::kScreenWidth, metal_gear::kScreenHeight, wope::ScaleMode::PixelArt);

        (void)audio_.initialize();
        events().dispatcher().sink<metal_gear::SfxEvent>().connect<&MetalGearApp::on_sfx>(this);

        load_palette_textures(palette_index_);

        auto& world = scene_.world();
        auto& reg = world.registry();

        state_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(state_entity_, "MissionState");
        reg.emplace<metal_gear::MissionStateComponent>(state_entity_);

        const wope::Vec2 vp{static_cast<wope::f32>(metal_gear::kScreenWidth),
                            static_cast<wope::f32>(metal_gear::kPlayfieldHeight)};

        world.add_system<metal_gear::SnakeMovementSystem>(wope::ecs::SystemPhase::Update, input(),
                                                          events());
        snake_action_system_ = &world.add_system<metal_gear::SnakeActionSystem>(
            wope::ecs::SystemPhase::Update, input(), events(), icon_tex_);
        stealth_ai_system_ = &world.add_system<metal_gear::StealthAISystem>(
            wope::ecs::SystemPhase::Update, reg, events(), icon_tex_);
        world.add_system<wope::systems::CollisionSystem>(wope::ecs::SystemPhase::Update, events());
        world.add_system<metal_gear::ProjectileAndInteractionSystem>(
            wope::ecs::SystemPhase::Update, reg, events());
        camera_system_ =
            &world.add_system<wope::systems::Camera2DSystem>(wope::ecs::SystemPhase::Update);
        world.add_system<wope::systems::SpriteAnimationSystem>(wope::ecs::SystemPhase::Update);

        world.add_system<wope::systems::RenderSystem>(wope::ecs::SystemPhase::Render, renderer(),
                                                      vp);
        overlay_system_ = &world.add_system<metal_gear::StealthOverlayRenderSystem>(
            wope::ecs::SystemPhase::Render, renderer(), vp,
            &metal_gear::get_palettes()[palette_index_], icon_tex_);
        debug_render_system_ = &world.add_system<wope::systems::ColliderDebugRenderSystem>(
            wope::ecs::SystemPhase::Render, renderer(), vp);

        load_stage(0U, true);
        scene_.on_load();
    }

    void on_update(wope::f32 dt) override {
        if (input().is_key_pressed(wope::KeyCode::Escape)) {
            quit();
            return;
        }

        if (input().is_key_pressed(wope::KeyCode::Num1)) {
            switch_palette(0U);
        } else if (input().is_key_pressed(wope::KeyCode::Num2)) {
            switch_palette(1U);
        } else if (input().is_key_pressed(wope::KeyCode::Num3)) {
            switch_palette(2U);
        }

        if ((input().is_key_pressed(wope::KeyCode::B) ||
             input().is_key_pressed(wope::KeyCode::F1)) &&
            debug_render_system_ != nullptr) {
            debug_render_system_->toggle();
        }

        auto& reg = scene_.world().registry();
        auto& state = reg.get<metal_gear::MissionStateComponent>(state_entity_);

        if (input().is_key_pressed(wope::KeyCode::M)) {
            state.radar_enabled = !state.radar_enabled;
            events().enqueue<metal_gear::SfxEvent>(metal_gear::SfxEvent{metal_gear::SfxId::Codec});
        }

        if (input().is_key_pressed(wope::KeyCode::R) ||
            input().is_gamepad_pressed(0U, wope::GamepadButton::Back)) {
            load_stage(state.stage_index,
                       state.status == metal_gear::StageStatus::GameOver ||
                           state.status == metal_gear::StageStatus::MissionComplete);
            return;
        }

        const bool confirm_pressed = input().is_key_pressed(wope::KeyCode::Enter) ||
                                     input().is_key_pressed(wope::KeyCode::P) ||
                                     input().is_gamepad_pressed(0U, wope::GamepadButton::Start);
        const bool start_briefing_key = confirm_pressed ||
                                        input().is_key_pressed(wope::KeyCode::Space) ||
                                        input().is_key_pressed(wope::KeyCode::Z) ||
                                        input().is_gamepad_pressed(0U, wope::GamepadButton::South);

        if (state.status == metal_gear::StageStatus::Briefing) {
            state.briefing_timer += dt;
            if (start_briefing_key) {
                state.status = metal_gear::StageStatus::Playing;
                events().enqueue<metal_gear::SfxEvent>(
                    metal_gear::SfxEvent{metal_gear::SfxId::Codec});
            }
            return;
        }

        if (state.status == metal_gear::StageStatus::StageClear) {
            if (start_briefing_key) {
                load_stage(state.stage_index + 1U, false);
            }
            return;
        }

        if (state.status == metal_gear::StageStatus::GameOver) {
            if (start_briefing_key) {
                load_stage(state.stage_index, false);
            }
            return;
        }

        if (state.status == metal_gear::StageStatus::MissionComplete) {
            if (start_briefing_key) {
                load_stage(0U, true);
            }
            return;
        }

        if (confirm_pressed) {
            state.status = (state.status == metal_gear::StageStatus::Playing)
                               ? metal_gear::StageStatus::Paused
                               : metal_gear::StageStatus::Playing;
            return;
        }

        if (state.status == metal_gear::StageStatus::Playing) {
            scene_.world().run_phase(wope::ecs::SystemPhase::Update, dt);
        }
    }

    void on_render() override {
        auto& reg = scene_.world().registry();
        const auto& pal = metal_gear::get_palettes()[palette_index_];
        const auto& state = reg.get<metal_gear::MissionStateComponent>(state_entity_);
        const auto cam = wope::components::resolve_primary_camera(reg);
        const auto canvas_frame = wope::components::compute_world_canvas_frame(
            cam.position,
            wope::Vec2{static_cast<wope::f32>(metal_gear::kScreenWidth),
                       static_cast<wope::f32>(metal_gear::kPlayfieldHeight)},
            cam.zoom);

        // Pass 1: Render world (base tilemap, Y-sorted sprites, foreground overhang tilemap,
        // vision cones, icons, ripples, optional collider debug boxes) onto 1:1 world canvas.
        renderer().set_render_target(world_canvas_);
        renderer().clear(pal.bg);
        scene_.world().run_phase(wope::ecs::SystemPhase::Render, 0.0F);

        // Pass 2: Render 160x16 tactical bottom HUD.
        renderer().set_render_target(hud_canvas_);
        render_hud(state, pal);

        // Pass 3: Composite world + HUD onto 160x144 screen canvas, then draw pixel-locked UI.
        renderer().set_render_target(screen_canvas_);
        renderer().clear(pal.black);
        renderer().draw_texture(
            world_canvas_, canvas_frame.canvas_src,
            wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(metal_gear::kScreenWidth),
                        static_cast<wope::f32>(metal_gear::kPlayfieldHeight)});
        renderer().draw_texture(
            hud_canvas_,
            wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(metal_gear::kScreenWidth),
                        static_cast<wope::f32>(metal_gear::kHudHeight)},
            wope::RectF{0.0F, static_cast<wope::f32>(metal_gear::kPlayfieldHeight),
                        static_cast<wope::f32>(metal_gear::kScreenWidth),
                        static_cast<wope::f32>(metal_gear::kHudHeight)});

        if (reg.valid(snake_entity_) &&
            reg.get<metal_gear::SnakeComponent>(snake_entity_).peeking &&
            state.status == metal_gear::StageStatus::Playing) {
            renderer().draw_rect_outline(
                wope::RectF{1.0F, 1.0F, static_cast<wope::f32>(metal_gear::kScreenWidth) - 2.0F,
                            static_cast<wope::f32>(metal_gear::kPlayfieldHeight) - 2.0F},
                pal.accent);
        }

        if (state.radar_enabled && state.status == metal_gear::StageStatus::Playing) {
            render_soliton_radar(state, pal);
        }

        // Brief border flash when transitioning into ALERT!
        if (state.alert_flash_timer > 0.0F) {
            renderer().draw_rect_outline(
                wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(metal_gear::kScreenWidth),
                            static_cast<wope::f32>(metal_gear::kPlayfieldHeight)},
                pal.alert_red);
            renderer().draw_rect_outline(
                wope::RectF{1.0F, 1.0F, static_cast<wope::f32>(metal_gear::kScreenWidth) - 2.0F,
                            static_cast<wope::f32>(metal_gear::kPlayfieldHeight) - 2.0F},
                pal.white);
        }

        if (state.status != metal_gear::StageStatus::Playing) {
            render_status_overlay(state, pal);
        }

        // Pass 4: Present aspect-preserving 160:144 canvas to window.
        renderer().set_render_target({});
        renderer().clear(pal.black);
        const wope::RectF dst = wope::compute_letterboxed_frame(
            renderer().output_size(),
            wope::Vec2{static_cast<wope::f32>(metal_gear::kScreenWidth),
                       static_cast<wope::f32>(metal_gear::kScreenHeight)},
            false);
        renderer().draw_texture(
            screen_canvas_,
            wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(metal_gear::kScreenWidth),
                        static_cast<wope::f32>(metal_gear::kScreenHeight)},
            dst);
    }

    void on_shutdown() override {
        events().dispatcher().sink<metal_gear::SfxEvent>().disconnect(this);
        audio_.shutdown();
        scene_.on_unload();
        release_textures();
        renderer().destroy_texture(world_canvas_);
        renderer().destroy_texture(hud_canvas_);
        renderer().destroy_texture(screen_canvas_);
        world_canvas_ = {};
        hud_canvas_ = {};
        screen_canvas_ = {};
    }

private:
    void on_sfx(const metal_gear::SfxEvent& event) {
        using wope::SynthWaveform;
        switch (event.id) {
            case metal_gear::SfxId::Alert:
                // Iconic piercing exclamation stinger!
                audio_.play_tone({.freq_start_hz = 1174.0F,
                                  .freq_end_hz = 1568.0F,
                                  .duration_sec = 0.09F,
                                  .volume = 0.30F,
                                  .waveform = SynthWaveform::Square,
                                  .delay_sec = 0.0F});
                audio_.play_tone({.freq_start_hz = 1568.0F,
                                  .freq_end_hz = 932.0F,
                                  .duration_sec = 0.24F,
                                  .volume = 0.28F,
                                  .waveform = SynthWaveform::Square,
                                  .delay_sec = 0.08F});
                break;
            case metal_gear::SfxId::Knock:
                audio_.play_tone({.freq_start_hz = 190.0F,
                                  .freq_end_hz = 80.0F,
                                  .duration_sec = 0.05F,
                                  .volume = 0.26F,
                                  .waveform = SynthWaveform::Triangle,
                                  .delay_sec = 0.0F});
                audio_.play_tone({.freq_start_hz = 220.0F,
                                  .freq_end_hz = 85.0F,
                                  .duration_sec = 0.05F,
                                  .volume = 0.24F,
                                  .waveform = SynthWaveform::Triangle,
                                  .delay_sec = 0.09F});
                break;
            case metal_gear::SfxId::FootstepNoise:
                audio_.play_tone({.freq_start_hz = 900.0F,
                                  .freq_end_hz = 320.0F,
                                  .duration_sec = 0.05F,
                                  .volume = 0.16F,
                                  .waveform = SynthWaveform::Noise});
                break;
            case metal_gear::SfxId::Punch:
                audio_.play_tone({.freq_start_hz = 280.0F,
                                  .freq_end_hz = 75.0F,
                                  .duration_sec = 0.08F,
                                  .volume = 0.25F,
                                  .waveform = SynthWaveform::Noise});
                break;
            case metal_gear::SfxId::Takedown:
                audio_.play_tone({.freq_start_hz = 210.0F,
                                  .freq_end_hz = 60.0F,
                                  .duration_sec = 0.14F,
                                  .volume = 0.28F,
                                  .waveform = SynthWaveform::Triangle});
                audio_.play_tone({.freq_start_hz = 480.0F,
                                  .freq_end_hz = 240.0F,
                                  .duration_sec = 0.09F,
                                  .volume = 0.16F,
                                  .waveform = SynthWaveform::Noise,
                                  .delay_sec = 0.04F});
                break;
            case metal_gear::SfxId::SocomShot:
                audio_.play_tone({.freq_start_hz = 1200.0F,
                                  .freq_end_hz = 220.0F,
                                  .duration_sec = 0.06F,
                                  .volume = 0.20F,
                                  .waveform = SynthWaveform::Noise});
                break;
            case metal_gear::SfxId::EnemyShot:
                audio_.play_tone({.freq_start_hz = 640.0F,
                                  .freq_end_hz = 110.0F,
                                  .duration_sec = 0.11F,
                                  .volume = 0.28F,
                                  .waveform = SynthWaveform::Square});
                break;
            case metal_gear::SfxId::Pickup:
                audio_.play_tone({.freq_start_hz = 660.0F,
                                  .freq_end_hz = 660.0F,
                                  .duration_sec = 0.06F,
                                  .volume = 0.20F,
                                  .waveform = SynthWaveform::Square,
                                  .delay_sec = 0.0F});
                audio_.play_tone({.freq_start_hz = 990.0F,
                                  .freq_end_hz = 990.0F,
                                  .duration_sec = 0.10F,
                                  .volume = 0.22F,
                                  .waveform = SynthWaveform::Square,
                                  .delay_sec = 0.06F});
                break;
            case metal_gear::SfxId::DoorOpen:
                audio_.play_tone({.freq_start_hz = 320.0F,
                                  .freq_end_hz = 640.0F,
                                  .duration_sec = 0.18F,
                                  .volume = 0.20F,
                                  .waveform = SynthWaveform::Triangle});
                break;
            case metal_gear::SfxId::Codec:
                audio_.play_tone({.freq_start_hz = 1480.0F,
                                  .freq_end_hz = 1480.0F,
                                  .duration_sec = 0.04F,
                                  .volume = 0.16F,
                                  .waveform = SynthWaveform::Square});
                break;
            case metal_gear::SfxId::PlayerHurt:
                audio_.play_tone({.freq_start_hz = 180.0F,
                                  .freq_end_hz = 65.0F,
                                  .duration_sec = 0.18F,
                                  .volume = 0.30F,
                                  .waveform = SynthWaveform::Square});
                break;
            case metal_gear::SfxId::Elevator:
                audio_.play_tone({.freq_start_hz = 440.0F,
                                  .freq_end_hz = 880.0F,
                                  .duration_sec = 0.18F,
                                  .volume = 0.22F,
                                  .waveform = SynthWaveform::Triangle});
                audio_.play_tone({.freq_start_hz = 880.0F,
                                  .freq_end_hz = 1320.0F,
                                  .duration_sec = 0.22F,
                                  .volume = 0.22F,
                                  .waveform = SynthWaveform::Triangle,
                                  .delay_sec = 0.16F});
                break;
        }
    }

    void switch_palette(wope::usize idx) {
        if (idx >= metal_gear::get_palettes().size() || idx == palette_index_) {
            return;
        }
        palette_index_ = idx;
        load_palette_textures(palette_index_);
        const auto& pal = metal_gear::get_palettes()[palette_index_];
        auto& reg = scene_.world().registry();

        if (reg.valid(base_map_entity_)) {
            reg.get<wope::components::TilemapComponent>(base_map_entity_).tileset = base_tiles_tex_;
        }
        if (reg.valid(fg_map_entity_)) {
            reg.get<wope::components::TilemapComponent>(fg_map_entity_).tileset = fg_tiles_tex_;
        }
        if (reg.valid(snake_entity_)) {
            reg.get<wope::components::SpriteComponent>(snake_entity_).texture = snake_tex_;
        }
        for (auto g : guards_) {
            if (reg.valid(g)) {
                reg.get<wope::components::SpriteComponent>(g).texture = guard_tex_;
            }
        }
        for (auto c : cameras_) {
            if (reg.valid(c)) {
                reg.get<wope::components::SpriteComponent>(c).texture = cam_tex_;
            }
        }
        auto pickup_view =
            reg.view<metal_gear::PickupComponent, wope::components::SpriteComponent>();
        for (auto p : pickup_view) {
            pickup_view.get<wope::components::SpriteComponent>(p).texture = icon_tex_;
        }
        auto proj_view =
            reg.view<metal_gear::ProjectileComponent, wope::components::SpriteComponent>();
        for (auto p : proj_view) {
            proj_view.get<wope::components::SpriteComponent>(p).texture = icon_tex_;
        }
        if (overlay_system_ != nullptr) {
            overlay_system_->set_palette(&pal);
            overlay_system_->set_icon_texture(icon_tex_);
        }
        if (snake_action_system_ != nullptr) {
            snake_action_system_->set_icon_texture(icon_tex_);
        }
        if (stealth_ai_system_ != nullptr) {
            stealth_ai_system_->set_icon_texture(icon_tex_);
        }
    }

    void release_textures() {
        renderer().destroy_texture(base_tiles_tex_);
        renderer().destroy_texture(fg_tiles_tex_);
        renderer().destroy_texture(snake_tex_);
        renderer().destroy_texture(guard_tex_);
        renderer().destroy_texture(cam_tex_);
        renderer().destroy_texture(icon_tex_);
        base_tiles_tex_ = {};
        fg_tiles_tex_ = {};
        snake_tex_ = {};
        guard_tex_ = {};
        cam_tex_ = {};
        icon_tex_ = {};
    }

    void load_palette_textures(wope::usize idx) {
        release_textures();
        const auto& pal = metal_gear::get_palettes()[idx];
        renderer().set_clear_color(pal.bg);

        const auto base_rgba = metal_gear::build_base_tileset_rgba(pal);
        base_tiles_tex_ = renderer().create_texture_rgba(
            metal_gear::kTilesetWidth, metal_gear::kTilesetHeight, base_rgba.data(),
            wope::TextureAlphaMode::Opaque);

        const auto fg_rgba = metal_gear::build_fg_tileset_rgba(pal);
        fg_tiles_tex_ = renderer().create_texture_rgba(
            metal_gear::kTilesetWidth, metal_gear::kTilesetHeight, fg_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto snake_rgba = metal_gear::build_snake_sheet_rgba(pal);
        snake_tex_ = renderer().create_texture_rgba(
            metal_gear::kSnakeSheetWidth, metal_gear::kSnakeSheetHeight, snake_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto guard_rgba = metal_gear::build_guard_sheet_rgba(pal);
        guard_tex_ = renderer().create_texture_rgba(
            metal_gear::kGuardSheetWidth, metal_gear::kGuardSheetHeight, guard_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto cam_rgba = metal_gear::build_camera_sheet_rgba(pal);
        cam_tex_ = renderer().create_texture_rgba(
            metal_gear::kCameraSheetWidth, metal_gear::kCameraSheetHeight, cam_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto icon_rgba = metal_gear::build_icon_sheet_rgba(pal);
        icon_tex_ = renderer().create_texture_rgba(
            metal_gear::kIconSheetWidth, metal_gear::kIconSheetHeight, icon_rgba.data(),
            wope::TextureAlphaMode::Cutout);
    }

    void clear_stage_entities() {
        auto& reg = scene_.world().registry();
        std::vector<entt::entity> to_destroy{};
        for (auto e : reg.storage<entt::entity>()) {
            if (e != state_entity_) {
                to_destroy.push_back(e);
            }
        }
        for (auto e : to_destroy) {
            if (reg.valid(e)) {
                reg.destroy(e);
            }
        }
        guards_.clear();
        cameras_.clear();
        base_map_entity_ = entt::null;
        fg_map_entity_ = entt::null;
        snake_entity_ = entt::null;
        punch_entity_ = entt::null;
        camera_entity_ = entt::null;
    }

    void load_stage(wope::u32 stage_index, bool reset_totals) {
        clear_stage_entities();
        auto& world = scene_.world();
        auto& reg = world.registry();

        const wope::u32 clamped_idx =
            std::min(stage_index, metal_gear::get_stage_count() - 1U);
        current_stage_ = metal_gear::build_stage(clamped_idx);

        auto& state = reg.get<metal_gear::MissionStateComponent>(state_entity_);
        const bool keep_radar = state.radar_enabled;
        const wope::u32 prev_alerts = reset_totals ? 0U : state.total_alerts;
        const wope::f32 prev_time = reset_totals ? 0.0F : state.mission_time;
        state = metal_gear::MissionStateComponent{
            .stage_index = clamped_idx,
            .status = metal_gear::StageStatus::Briefing,
            .alert_phase = metal_gear::AlertPhase::Infiltration,
            .radar_enabled = keep_radar,
            .total_alerts = prev_alerts,
            .mission_time = prev_time,
        };

        // Base tilemap (collision flags + floors/walls/vents/crates).
        base_map_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(base_map_entity_, "BaseTilemap");
        reg.emplace<wope::components::TransformComponent>(base_map_entity_);
        reg.emplace<wope::components::TilemapComponent>(
            base_map_entity_,
            wope::components::TilemapComponent{
                .width = metal_gear::kMapCols,
                .height = metal_gear::kMapRows,
                .tile_size = metal_gear::kTileSize,
                .tileset = base_tiles_tex_,
                .tileset_columns = metal_gear::kTilesetCols,
                .sort_layer = -100,
                .tiles = current_stage_.base_tiles,
                .solid_tiles = metal_gear::build_base_tile_flags(),
                .transparent_zero = false,
            });

        // Foreground overhang tilemap (overhead air ducts drawn over Snake!).
        fg_map_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(fg_map_entity_, "ForegroundTilemap");
        reg.emplace<wope::components::TransformComponent>(fg_map_entity_);
        reg.emplace<wope::components::TilemapComponent>(
            fg_map_entity_,
            wope::components::TilemapComponent{
                .width = metal_gear::kMapCols,
                .height = metal_gear::kMapRows,
                .tile_size = metal_gear::kTileSize,
                .tileset = fg_tiles_tex_,
                .tileset_columns = metal_gear::kTilesetCols,
                .sort_layer = 20,
                .tiles = current_stage_.fg_tiles,
                .solid_tiles = {},
                .transparent_zero = true,
            });

        // Register locked blast door trigger entities.
        for (wope::u32 y = 0U; y < metal_gear::kMapRows; ++y) {
            for (wope::u32 x = 0U; x < metal_gear::kMapCols; ++x) {
                const wope::u16 tid =
                    current_stage_.base_tiles[static_cast<wope::usize>(y * metal_gear::kMapCols + x)];
                if (tid == static_cast<wope::u16>(metal_gear::TileId::LockedDoor)) {
                    const auto d = world.create_entity();
                    reg.emplace<metal_gear::DoorTriggerComponent>(
                        d, metal_gear::DoorTriggerComponent{
                               .tile_x = static_cast<wope::i32>(x),
                               .tile_y = static_cast<wope::i32>(y),
                               .open = false,
                           });
                }
            }
        }

        // Exit elevator trigger.
        const auto exit_ent = world.create_entity();
        reg.emplace<wope::components::TransformComponent>(
            exit_ent,
            wope::components::TransformComponent{
                .position = {static_cast<wope::f32>(current_stage_.exit_tile_x *
                                                    static_cast<wope::i32>(metal_gear::kTileSize)),
                             static_cast<wope::f32>(current_stage_.exit_tile_y *
                                                    static_cast<wope::i32>(metal_gear::kTileSize)),
                             0.0F}});
        reg.emplace<wope::components::TriggerColliderComponent>(
            exit_ent, wope::components::TriggerColliderComponent{
                          .bounds = {.offset = {2.0F, 2.0F}, .size = {12.0F, 12.0F}},
                          .layer = wope::collision_layer::kTrigger,
                          .mask = wope::collision_layer::kPlayer,
                          .active = true,
                      });
        reg.emplace<metal_gear::StageExitComponent>(exit_ent);

        // Snake player + punch hitbox entity.
        snake_entity_ = world.create_entity();
        punch_entity_ = world.create_entity();

        reg.emplace<wope::components::TagComponent>(punch_entity_, "SnakePunch");
        reg.emplace<wope::components::TransformComponent>(punch_entity_);
        reg.emplace<wope::components::HitboxComponent>(
            punch_entity_, wope::components::HitboxComponent{
                               .bounds = {.offset = {2.0F, 2.0F}, .size = {12.0F, 12.0F}},
                               .layer = wope::collision_layer::kPlayerAttack,
                               .mask = wope::collision_layer::kEnemy,
                               .damage = 1,
                               .knockback = 0.0F,
                               .owner = snake_entity_,
                               .active = false,
                           });

        reg.emplace<wope::components::TagComponent>(snake_entity_, "Snake");
        reg.emplace<wope::components::TransformComponent>(
            snake_entity_,
            wope::components::TransformComponent{
                .position = {static_cast<wope::f32>(current_stage_.player_tile_x *
                                                    static_cast<wope::i32>(metal_gear::kTileSize)),
                             static_cast<wope::f32>(current_stage_.player_tile_y *
                                                    static_cast<wope::i32>(metal_gear::kTileSize)),
                             0.0F}});
        reg.emplace<wope::components::VelocityComponent>(snake_entity_);
        reg.emplace<wope::components::WallColliderComponent>(
            snake_entity_, wope::components::WallColliderComponent{
                               .bounds = {.offset = {3.0F, 5.0F}, .size = {10.0F, 10.0F}},
                               .corner_nudge = true,
                               .active = true,
                               .tile_mask = static_cast<wope::u8>(
                                   wope::tile_flag::kSolid | wope::tile_flag::kBlocksStanding),
                               .snap_to_wall = true,
                           });
        reg.emplace<wope::components::HurtboxComponent>(
            snake_entity_, wope::components::HurtboxComponent{
                               .bounds = {.offset = {3.0F, 3.0F}, .size = {10.0F, 11.0F}},
                               .layer = wope::collision_layer::kPlayer,
                               .mask = wope::collision_layer::kEnemyAttack,
                               .active = true,
                           });
        reg.emplace<wope::components::SpriteComponent>(
            snake_entity_, wope::components::SpriteComponent{
                               .texture = snake_tex_,
                               .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                               .size = {16.0F, 16.0F},
                               .sort_layer = 10,
                           });
        reg.emplace<wope::components::SpriteAnimationComponent>(
            snake_entity_, wope::components::SpriteAnimationComponent{
                               .current_frame = 0U,
                               .frame_count = 2U,
                               .frame_duration = 0.14F,
                               .timer = 0.0F,
                               .playing = false,
                               .loop = true,
                               .frame_width = 16,
                               .frame_height = 16,
                               .row = static_cast<wope::i32>(current_stage_.player_facing),
                           });
        reg.emplace<metal_gear::SnakeComponent>(
            snake_entity_, metal_gear::SnakeComponent{
                               .facing = current_stage_.player_facing,
                               .last_move_axis = current_stage_.player_facing,
                               .has_box = current_stage_.start_with_box,
                               .has_socom = current_stage_.start_with_socom,
                               .weapon = current_stage_.start_with_socom
                                             ? metal_gear::EquippedWeapon::Socom
                                             : metal_gear::EquippedWeapon::Fist,
                               .ammo = current_stage_.start_ammo,
                               .rations = current_stage_.start_rations,
                               .punch_hitbox = punch_entity_,
                           });

        // Guards.
        for (const auto& gs : current_stage_.guards) {
            const auto g = world.create_entity();
            guards_.push_back(g);
            std::vector<wope::Vec2> patrol_world{};
            for (const auto& wp : gs.patrol_tiles) {
                patrol_world.push_back(wope::Vec2{
                    static_cast<wope::f32>(wp.first * static_cast<wope::i32>(metal_gear::kTileSize)) +
                        8.0F,
                    static_cast<wope::f32>(
                        wp.second * static_cast<wope::i32>(metal_gear::kTileSize)) +
                        8.0F});
            }
            reg.emplace<wope::components::TagComponent>(g, "Guard");
            reg.emplace<wope::components::TransformComponent>(
                g, wope::components::TransformComponent{
                       .position = {static_cast<wope::f32>(
                                        gs.tile_x * static_cast<wope::i32>(metal_gear::kTileSize)),
                                    static_cast<wope::f32>(
                                        gs.tile_y * static_cast<wope::i32>(metal_gear::kTileSize)),
                                    0.0F}});
            reg.emplace<wope::components::VelocityComponent>(g);
            reg.emplace<wope::components::WallColliderComponent>(
                g, wope::components::WallColliderComponent{
                       .bounds = {.offset = {3.0F, 5.0F}, .size = {10.0F, 10.0F}},
                       .corner_nudge = true,
                       .active = true,
                       .tile_mask = static_cast<wope::u8>(wope::tile_flag::kSolid |
                                                          wope::tile_flag::kBlocksStanding),
                       .snap_to_wall = true,
                   });
            reg.emplace<wope::components::HurtboxComponent>(
                g, wope::components::HurtboxComponent{
                       .bounds = {.offset = {2.0F, 2.0F}, .size = {12.0F, 12.0F}},
                       .layer = wope::collision_layer::kEnemy,
                       .mask = wope::collision_layer::kPlayerAttack,
                       .active = true,
                   });
            reg.emplace<wope::components::SpriteComponent>(
                g, wope::components::SpriteComponent{
                       .texture = guard_tex_,
                       .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                       .size = {16.0F, 16.0F},
                       .sort_layer = 9,
                   });
            reg.emplace<wope::components::SpriteAnimationComponent>(
                g, wope::components::SpriteAnimationComponent{
                       .current_frame = 0U,
                       .frame_count = 2U,
                       .frame_duration = 0.22F,
                       .timer = 0.0F,
                       .playing = false,
                       .loop = true,
                       .frame_width = 16,
                       .frame_height = 16,
                       .row = static_cast<wope::i32>(gs.initial_facing),
                   });
            reg.emplace<metal_gear::GuardAIComponent>(
                g, metal_gear::GuardAIComponent{
                       .facing = gs.initial_facing,
                       .view_angle = metal_gear::direction_to_angle(gs.initial_facing),
                       .patrol_points = std::move(patrol_world),
                   });
        }

        // Security cameras.
        for (const auto& cs : current_stage_.cameras) {
            const auto c = world.create_entity();
            cameras_.push_back(c);
            reg.emplace<wope::components::TagComponent>(c, "SecurityCamera");
            reg.emplace<wope::components::TransformComponent>(
                c, wope::components::TransformComponent{
                       .position = {static_cast<wope::f32>(
                                        cs.tile_x * static_cast<wope::i32>(metal_gear::kTileSize)),
                                    static_cast<wope::f32>(
                                        cs.tile_y * static_cast<wope::i32>(metal_gear::kTileSize)),
                                    0.0F}});
            reg.emplace<wope::components::HurtboxComponent>(
                c, wope::components::HurtboxComponent{
                       .bounds = {.offset = {2.0F, 2.0F}, .size = {12.0F, 12.0F}},
                       .layer = wope::collision_layer::kEnemy,
                       .mask = wope::collision_layer::kPlayerAttack,
                       .active = true,
                   });
            reg.emplace<wope::components::SpriteComponent>(
                c, wope::components::SpriteComponent{
                       .texture = cam_tex_,
                       .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                       .size = {16.0F, 16.0F},
                       .sort_layer = 12,
                   });
            reg.emplace<metal_gear::SecurityCameraComponent>(
                c, metal_gear::SecurityCameraComponent{
                       .base_angle = cs.base_angle,
                       .current_angle = cs.base_angle,
                       .sweep_half_arc = cs.sweep_half_arc,
                       .sweep_speed = cs.sweep_speed,
                       .range = cs.range,
                   });
        }

        // Pickups.
        for (const auto& ps : current_stage_.pickups) {
            const auto p = world.create_entity();
            metal_gear::IconId icon = metal_gear::IconId::Ration;
            switch (ps.kind) {
                case metal_gear::PickupKind::Keycard: icon = metal_gear::IconId::Keycard; break;
                case metal_gear::PickupKind::Ration: icon = metal_gear::IconId::Ration; break;
                case metal_gear::PickupKind::Socom: icon = metal_gear::IconId::Socom; break;
                case metal_gear::PickupKind::CardboardBox: icon = metal_gear::IconId::Box; break;
                case metal_gear::PickupKind::Ammo: icon = metal_gear::IconId::Bullet; break;
            }
            reg.emplace<wope::components::TransformComponent>(
                p, wope::components::TransformComponent{
                       .position = {static_cast<wope::f32>(
                                        ps.tile_x * static_cast<wope::i32>(metal_gear::kTileSize)) +
                                        4.0F,
                                    static_cast<wope::f32>(
                                        ps.tile_y * static_cast<wope::i32>(metal_gear::kTileSize)) +
                                        4.0F,
                                    0.0F}});
            reg.emplace<wope::components::SpriteComponent>(
                p, wope::components::SpriteComponent{
                       .texture = icon_tex_,
                       .source_rect = {static_cast<wope::f32>(static_cast<wope::u32>(icon) *
                                                              metal_gear::kIconSize),
                                       0.0F, 8.0F, 8.0F},
                       .size = {8.0F, 8.0F},
                       .sort_layer = 5,
                   });
            reg.emplace<wope::components::TriggerColliderComponent>(
                p, wope::components::TriggerColliderComponent{
                       .bounds = {.offset = {-2.0F, -2.0F}, .size = {12.0F, 12.0F}},
                       .layer = wope::collision_layer::kTrigger,
                       .mask = wope::collision_layer::kPlayer,
                       .active = true,
                   });
            reg.emplace<metal_gear::PickupComponent>(
                p, metal_gear::PickupComponent{.kind = ps.kind, .amount = ps.amount});
        }

        // Smooth 2D follow camera with corner-peek look-ahead and world clamping.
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
        reg.emplace<wope::components::CameraFollow2DComponent>(
            camera_entity_,
            wope::components::CameraFollow2DComponent{
                .target = snake_entity_,
                .target_center_offset = {8.0F, 8.0F},
                .viewport_size = {static_cast<wope::f32>(metal_gear::kScreenWidth),
                                  static_cast<wope::f32>(metal_gear::kPlayfieldHeight)},
                .world_bounds = {0.0F, 0.0F,
                                 static_cast<wope::f32>(metal_gear::kMapCols *
                                                        metal_gear::kTileSize),
                                 static_cast<wope::f32>(metal_gear::kMapRows *
                                                        metal_gear::kTileSize)},
                .follow_smoothing = 10.0F,
                .look_smoothing = 7.5F,
                .clamp_to_bounds = true,
                .snap_next_frame = true,
                .active = true,
            });

        if (camera_system_ != nullptr) {
            camera_system_->update(reg, 0.0F);
        }
    }

    void render_soliton_radar(const metal_gear::MissionStateComponent& state,
                              const metal_gear::MgsPalette& pal) {
        const wope::f32 rx = static_cast<wope::f32>(metal_gear::kScreenWidth) - 42.0F;
        const wope::f32 ry = 2.0F;
        const wope::f32 rw = 40.0F;
        const wope::f32 rh = 30.0F;

        renderer().draw_rect_filled({rx, ry, rw, rh}, pal.radar_bg);
        renderer().draw_rect_outline({rx, ry, rw, rh}, pal.radar_fg);

        if (state.alert_phase == metal_gear::AlertPhase::Alert) {
            // Classic JAMMING overlay during Alert.
            for (wope::i32 y = 2; y < 28; y += 3) {
                const wope::f32 xoff = static_cast<wope::f32>(
                    (static_cast<wope::u32>(state.mission_time * 60.0F) +
                     static_cast<wope::u32>(y * 7)) %
                    9U);
                renderer().draw_line({rx + 2.0F + xoff, ry + static_cast<wope::f32>(y)},
                                     {rx + rw - 3.0F, ry + static_cast<wope::f32>(y)},
                                     pal.alert_red);
            }
            wope::draw_pixel_text(renderer(), {rx + 6.0F, ry + 12.0F}, "JAMMING", pal.white, 1);
            return;
        }

        auto& reg = scene_.world().registry();
        const wope::f32 map_w = static_cast<wope::f32>(metal_gear::kMapCols * metal_gear::kTileSize);
        const wope::f32 map_h = static_cast<wope::f32>(metal_gear::kMapRows * metal_gear::kTileSize);
        const wope::f32 sx = (rw - 4.0F) / map_w;
        const wope::f32 sy = (rh - 4.0F) / map_h;

        // Draw walls on radar.
        if (reg.valid(base_map_entity_)) {
            const auto& map = reg.get<wope::components::TilemapComponent>(base_map_entity_);
            for (wope::u32 ty = 0U; ty < map.height; ++ty) {
                for (wope::u32 tx = 0U; tx < map.width; ++tx) {
                    if (map.has_tile_flag(static_cast<wope::i32>(tx), static_cast<wope::i32>(ty),
                                          wope::tile_flag::kSolid)) {
                        const wope::f32 px = rx + 2.0F + static_cast<wope::f32>(tx * 16U) * sx;
                        const wope::f32 py = ry + 2.0F + static_cast<wope::f32>(ty * 16U) * sy;
                        renderer().draw_rect_filled({px, py, 2.0F, 2.0F}, pal.wall_face);
                    }
                }
            }
        }

        // Draw exit blip.
        const wope::f32 ex =
            rx + 2.0F + static_cast<wope::f32>(current_stage_.exit_tile_x * 16 + 8) * sx;
        const wope::f32 ey =
            ry + 2.0F + static_cast<wope::f32>(current_stage_.exit_tile_y * 16 + 8) * sy;
        renderer().draw_point({ex, ey}, pal.caution_amber);

        // Draw guard blips and mini sight vectors.
        auto gview =
            reg.view<metal_gear::GuardAIComponent, wope::components::TransformComponent>();
        for (auto g : gview) {
            const auto& guard = gview.get<metal_gear::GuardAIComponent>(g);
            if (guard.state == metal_gear::GuardState::Stunned) {
                continue;
            }
            const auto& tf = gview.get<wope::components::TransformComponent>(g);
            const wope::Vec2 rp{rx + 2.0F + (tf.position.x + 8.0F) * sx,
                                ry + 2.0F + (tf.position.y + 8.0F) * sy};
            const wope::Vec2 dir = wope::angle_to_vec2(guard.view_angle);
            renderer().draw_line(rp, {rp.x + dir.x * 5.0F, rp.y + dir.y * 5.0F}, pal.alert_red);
            renderer().draw_point(rp, pal.alert_red);
        }

        // Draw Snake blip.
        if (reg.valid(snake_entity_)) {
            const auto& tf = reg.get<wope::components::TransformComponent>(snake_entity_);
            renderer().draw_rect_filled({rx + 1.0F + (tf.position.x + 8.0F) * sx,
                                         ry + 1.0F + (tf.position.y + 8.0F) * sy, 2.0F, 2.0F},
                                        pal.white);
        }
    }

    void render_status_overlay(const metal_gear::MissionStateComponent& state,
                               const metal_gear::MgsPalette& pal) {
        const wope::RectF box{10.0F, 34.0F, 140.0F, 60.0F};
        renderer().draw_rect_filled(box, pal.radar_bg);
        renderer().draw_rect_outline(box, pal.radar_fg);
        renderer().draw_rect_outline({box.x + 2.0F, box.y + 2.0F, box.w - 4.0F, box.h - 4.0F},
                                     pal.wall_top);

        if (state.status == metal_gear::StageStatus::Briefing) {
            wope::draw_pixel_text(renderer(), {18.0F, 42.0F}, "CODEC 140.85", pal.accent, 1);
            wope::draw_pixel_text(renderer(), {18.0F, 52.0F}, current_stage_.name, pal.white, 1);
            wope::draw_pixel_text(renderer(), {18.0F, 64.0F}, current_stage_.codec_line1,
                                  pal.radar_fg, 1);
            wope::draw_pixel_text(renderer(), {18.0F, 72.0F}, current_stage_.codec_line2,
                                  pal.radar_fg, 1);
            wope::draw_pixel_text(renderer(), {28.0F, 83.0F}, "PRESS SPACE/ENTER", pal.caution_amber,
                                  1);
        } else if (state.status == metal_gear::StageStatus::Paused) {
            wope::draw_pixel_text(renderer(), {58.0F, 52.0F}, "PAUSED", pal.white, 1);
            wope::draw_pixel_text(renderer(), {28.0F, 68.0F}, "ENTER:RESUME R:RST", pal.radar_fg, 1);
        } else if (state.status == metal_gear::StageStatus::StageClear) {
            wope::draw_pixel_text(renderer(), {32.0F, 48.0F}, "AREA CLEAR", pal.accent, 1);
            char buf[32]{};
            std::snprintf(buf, sizeof(buf), "ALERTS: %u", state.total_alerts);
            wope::draw_pixel_text(renderer(), {40.0F, 62.0F}, buf, pal.white, 1);
            wope::draw_pixel_text(renderer(), {28.0F, 78.0F}, "SPACE: NEXT STAGE", pal.caution_amber,
                                  1);
        } else if (state.status == metal_gear::StageStatus::GameOver) {
            wope::draw_pixel_text(renderer(), {32.0F, 48.0F}, "SNAKE? SNAKE!", pal.alert_red, 1);
            wope::draw_pixel_text(renderer(), {40.0F, 62.0F}, "MISSION FAILED", pal.white, 1);
            wope::draw_pixel_text(renderer(), {34.0F, 78.0F}, "SPACE: CONTINUE", pal.caution_amber,
                                  1);
        } else if (state.status == metal_gear::StageStatus::MissionComplete) {
            wope::draw_pixel_text(renderer(), {20.0F, 46.0F}, "MISSION COMPLETE", pal.accent, 1);
            char buf[32]{};
            std::snprintf(buf, sizeof(buf), "ALERTS:%u T:%us", state.total_alerts,
                          static_cast<wope::u32>(state.mission_time));
            wope::draw_pixel_text(renderer(), {26.0F, 60.0F}, buf, pal.white, 1);
            const char* rank = state.total_alerts == 0U ? "RANK: FOX" : "RANK: HOUND";
            wope::draw_pixel_text(renderer(), {40.0F, 70.0F}, rank, pal.caution_amber, 1);
            wope::draw_pixel_text(renderer(), {34.0F, 82.0F}, "SPACE: PLAY AGAIN", pal.radar_fg, 1);
        }
    }

    void render_hud(const metal_gear::MissionStateComponent& state,
                    const metal_gear::MgsPalette& pal) {
        renderer().draw_rect_filled({0.0F, 0.0F, 160.0F, 16.0F}, pal.black);
        renderer().draw_rect_filled({0.0F, 0.0F, 160.0F, 1.0F}, pal.radar_fg);

        auto& reg = scene_.world().registry();
        wope::i32 hp = 0;
        wope::i32 max_hp = 4;
        wope::i32 ammo = 0;
        wope::i32 rations = 0;
        bool has_box = false;
        bool is_socom = false;
        metal_gear::SnakePosture posture = metal_gear::SnakePosture::Standing;
        if (reg.valid(snake_entity_)) {
            const auto& snake = reg.get<metal_gear::SnakeComponent>(snake_entity_);
            hp = snake.hp;
            max_hp = snake.max_hp;
            ammo = snake.ammo;
            rations = snake.rations;
            has_box = snake.has_box;
            is_socom = (snake.weapon == metal_gear::EquippedWeapon::Socom && snake.has_socom);
            posture = snake.posture;
        }

        // LIFE label and discrete bar.
        wope::draw_pixel_text(renderer(), {3.0F, 3.0F}, "LIFE", pal.radar_fg, 1);
        for (wope::i32 i = 0; i < max_hp; ++i) {
            const wope::Color seg = i < hp ? pal.accent : pal.wall_dark;
            renderer().draw_rect_filled({21.0F + static_cast<wope::f32>(i * 7), 3.0F, 5.0F, 5.0F},
                                        seg);
        }

        // Posture / stage indicator bottom-left.
        const char* p_str = "STN";
        if (posture == metal_gear::SnakePosture::Crawling) {
            p_str = "CRW";
        } else if (posture == metal_gear::SnakePosture::WallPressed) {
            p_str = "WLL";
        } else if (posture == metal_gear::SnakePosture::CardboardBox) {
            p_str = "BOX";
        }
        char left_info[24]{};
        std::snprintf(left_info, sizeof(left_info), "S%u %s", state.stage_index + 1U, p_str);
        wope::draw_pixel_text(renderer(), {3.0F, 10.0F}, left_info, pal.white, 1);

        // Alert status center.
        const char* phase_lbl = "INF";
        wope::Color phase_col = pal.accent;
        if (state.alert_phase == metal_gear::AlertPhase::Alert) {
            phase_lbl = "ALT";
            phase_col = pal.alert_red;
        } else if (state.alert_phase == metal_gear::AlertPhase::Evasion) {
            phase_lbl = "EVA";
            phase_col = pal.caution_amber;
        } else if (state.alert_phase == metal_gear::AlertPhase::Caution) {
            phase_lbl = "CAU";
            phase_col = pal.caution_amber;
        }
        char phase_buf[16]{};
        if (state.alert_phase == metal_gear::AlertPhase::Infiltration) {
            std::snprintf(phase_buf, sizeof(phase_buf), "%s", phase_lbl);
        } else {
            std::snprintf(phase_buf, sizeof(phase_buf), "%s%u", phase_lbl,
                          static_cast<wope::u32>(std::ceil(state.phase_timer)));
        }
        wope::draw_pixel_text(renderer(), {58.0F, 6.0F}, phase_buf, phase_col, 1);

        // Weapon + Ammo + Items right.
        char wpn_buf[20]{};
        if (is_socom) {
            std::snprintf(wpn_buf, sizeof(wpn_buf), "SCM:%d", ammo);
        } else {
            std::snprintf(wpn_buf, sizeof(wpn_buf), "FIST");
        }
        wope::draw_pixel_text(renderer(), {92.0F, 3.0F}, wpn_buf, pal.white, 1);

        char item_buf[24]{};
        std::snprintf(item_buf, sizeof(item_buf), "%s %s R%d", has_box ? "BX" : "--",
                      state.has_keycard ? "KC" : "--", rations);
        wope::draw_pixel_text(renderer(), {92.0F, 10.0F}, item_buf, pal.caution_amber, 1);
    }

    wope::Scene scene_{"Metal Gear GB"};
    wope::AudioDevice audio_{};
    metal_gear::StageData current_stage_{};

    wope::ecs::Entity state_entity_{entt::null};
    wope::ecs::Entity base_map_entity_{entt::null};
    wope::ecs::Entity fg_map_entity_{entt::null};
    wope::ecs::Entity snake_entity_{entt::null};
    wope::ecs::Entity punch_entity_{entt::null};
    wope::ecs::Entity camera_entity_{entt::null};
    std::vector<wope::ecs::Entity> guards_{};
    std::vector<wope::ecs::Entity> cameras_{};

    metal_gear::SnakeActionSystem* snake_action_system_{nullptr};
    metal_gear::StealthAISystem* stealth_ai_system_{nullptr};
    wope::systems::Camera2DSystem* camera_system_{nullptr};
    metal_gear::StealthOverlayRenderSystem* overlay_system_{nullptr};
    wope::systems::ColliderDebugRenderSystem* debug_render_system_{nullptr};

    wope::TextureHandle world_canvas_{};
    wope::TextureHandle hud_canvas_{};
    wope::TextureHandle screen_canvas_{};
    wope::TextureHandle base_tiles_tex_{};
    wope::TextureHandle fg_tiles_tex_{};
    wope::TextureHandle snake_tex_{};
    wope::TextureHandle guard_tex_{};
    wope::TextureHandle cam_tex_{};
    wope::TextureHandle icon_tex_{};
    wope::usize palette_index_{0U};
};

int main() {
    MetalGearApp app{};
    return app.run();
}
