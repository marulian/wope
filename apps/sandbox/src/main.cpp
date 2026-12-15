#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "game_components.hpp"
#include "game_systems.hpp"
#include "gb_art.hpp"
#include "wope/wope.hpp"

namespace {

constexpr wope::u32 kScreenWidth = 160U;
constexpr wope::u32 kScreenHeight = 144U;
constexpr wope::u32 kPlayfieldHeight = 128U;
constexpr wope::u32 kHudHeight = kScreenHeight - kPlayfieldHeight;
constexpr wope::u32 kWindowScale = 5U;

// Oversized 1:1 world canvas sized for min_zoom = 0.25x (640x512) plus a 2px sampling gutter.
constexpr wope::u32 kWorldCanvasWidth = 642U;
constexpr wope::u32 kWorldCanvasHeight = 514U;

constexpr wope::u32 kMapWidth = 20U;
constexpr wope::u32 kMapHeight = 16U;

// 2x2 Game Boy screens (20x16 tiles):
//   (0,0) Village Square   | (1,0) Lakeside Pond
//   (0,1) Forest Clearing  | (1,1) Stone Shrine
// Legend:
//   . = Grass, * = Flowers, = = Dirt Path, T = Tree, b = Bush, ~ = Water,
//   R = Rock,  ^ = Roof,    # = Wall,      D = Door, ! = Sign, F = Fence
constexpr std::array<const char*, kMapHeight> kWorldMapLayout = {
    "TTTTTTTTTTTTTTTTTTTT",  // 0
    "T..^^^..*TTTTT..*..T",  // 1
    "T..###.b.TT*..~~~..T",  // 2
    "T..#D#..*TTb.~~~~..T",  // 3
    "T...=====..b.~~~~b.T",  // 4  <- East/West path seam at col 9..10
    "T.*.=!===..======..T",  // 5
    "T.b.=..b.TT..=.*..bT",  // 6
    "TTTT==TTTTTTTT==TTTT",  // 7  <- North/South path seams at cols 4..5 and 14..15
    "TTTT==TTTTTTTT==TTTT",  // 8
    "T.*.=..b.TT..====*.T",  // 9
    "T.R.=*...TTb.R..=R.T",  // 10
    "T...=====..===..=..T",  // 11 <- East/West path seam at col 9..10
    "T.b.*..==..=.*==*..T",  // 12
    "T..R.b..*TT..~~~~..T",  // 13
    "T.*...R..TT*~~~~~*.T",  // 14
    "TTTTTTTTTTTTTTTTTTTT",  // 15
};

[[nodiscard]] wope::u16 char_to_tile(char ch) noexcept {
    using sandbox::TileId;
    switch (ch) {
        case '.':
            return static_cast<wope::u16>(TileId::Grass);
        case '*':
            return static_cast<wope::u16>(TileId::Flowers);
        case '=':
            return static_cast<wope::u16>(TileId::Path);
        case 'T':
            return static_cast<wope::u16>(TileId::Tree);
        case 'b':
            return static_cast<wope::u16>(TileId::Bush);
        case '~':
            return static_cast<wope::u16>(TileId::Water);
        case 'R':
            return static_cast<wope::u16>(TileId::Rock);
        case '^':
            return static_cast<wope::u16>(TileId::Roof);
        case '#':
            return static_cast<wope::u16>(TileId::Wall);
        case 'D':
            return static_cast<wope::u16>(TileId::Door);
        case '!':
            return static_cast<wope::u16>(TileId::Sign);
        case 'F':
            return static_cast<wope::u16>(TileId::Fence);
        default:
            return static_cast<wope::u16>(TileId::Grass);
    }
}

[[nodiscard]] std::vector<wope::u16> build_world_tiles() {
    std::vector<wope::u16> tiles{};
    tiles.reserve(static_cast<wope::usize>(kMapWidth) * static_cast<wope::usize>(kMapHeight));
    for (wope::u32 y = 0U; y < kMapHeight; ++y) {
        const char* row = kWorldMapLayout[y];
        for (wope::u32 x = 0U; x < kMapWidth; ++x) {
            tiles.push_back(char_to_tile(row[x]));
        }
    }
    return tiles;
}

[[nodiscard]] std::vector<wope::u8> build_solid_flags() {
    using sandbox::TileId;
    std::vector<wope::u8> solid(static_cast<wope::usize>(TileId::Count), 0U);
    solid[static_cast<wope::usize>(TileId::Tree)] = 1U;
    solid[static_cast<wope::usize>(TileId::Bush)] = 1U;
    solid[static_cast<wope::usize>(TileId::Water)] = 1U;
    solid[static_cast<wope::usize>(TileId::Rock)] = 1U;
    solid[static_cast<wope::usize>(TileId::Roof)] = 1U;
    solid[static_cast<wope::usize>(TileId::Wall)] = 1U;
    solid[static_cast<wope::usize>(TileId::Sign)] = 1U;
    solid[static_cast<wope::usize>(TileId::Fence)] = 1U;
    return solid;
}

}  // namespace

class SandboxApp final : public wope::Application {
public:
    SandboxApp()
        : wope::Application(wope::ApplicationConfig{
              .title = "WOPE - Game Boy Top-Down (WASD move, Space/Z attack, +/-/Wheel zoom, B boxes)",
              .width = kScreenWidth * kWindowScale,
              .height = kScreenHeight * kWindowScale,
              .logical_width = 0U,
              .logical_height = 0U,
              .integer_scale = false,
              .vsync = true,
              .resizable = true,
              .fixed_timestep = 1.0F / 60.0F,
          }) {}

protected:
    void on_init() override {
        auto& world = scene_.world();
        auto& reg = world.registry();

        world_canvas_ = renderer().create_render_target(
            kWorldCanvasWidth, kWorldCanvasHeight, wope::ScaleMode::PixelArt);
        hud_canvas_ = renderer().create_render_target(
            kScreenWidth, kHudHeight, wope::ScaleMode::PixelArt);

        load_palette_textures(palette_index_);

        // Tilemap entity (20x16 tiles = 2x2 Game Boy screens).
        tilemap_entity_ = world.create_entity();
        reg.emplace<wope::components::TagComponent>(tilemap_entity_, "OverworldTilemap");
        reg.emplace<wope::components::TransformComponent>(tilemap_entity_);
        reg.emplace<wope::components::TilemapComponent>(
            tilemap_entity_, wope::components::TilemapComponent{
                                 .width = kMapWidth,
                                 .height = kMapHeight,
                                 .tile_size = sandbox::kTileSize,
                                 .tileset = tileset_tex_,
                                 .tileset_columns = sandbox::kTilesetCols,
                                 .sort_layer = -100,
                                 .tiles = build_world_tiles(),
                                 .solid_tiles = build_solid_flags(),
                             });

        // Camera entity (screen-by-screen Link's Awakening style panning + zoom).
        const auto camera_entity = world.create_entity();
        reg.emplace<wope::components::TagComponent>(camera_entity, "MainCamera");
        reg.emplace<wope::components::TransformComponent>(camera_entity);
        reg.emplace<wope::components::CameraComponent>(
            camera_entity, wope::components::CameraComponent{
                               .projection = wope::components::ProjectionType::Orthographic,
                               .zoom = 1.0F,
                               .min_zoom = 0.25F,
                               .max_zoom = 3.0F,
                               .is_primary = true,
                           });
        reg.emplace<sandbox::ScreenCameraComponent>(
            camera_entity, sandbox::ScreenCameraComponent{
                               .screen_x = 0,
                               .screen_y = 0,
                               .screen_cols = 2,
                               .screen_rows = 2,
                               .screen_width = static_cast<wope::f32>(kScreenWidth),
                               .screen_height = static_cast<wope::f32>(kPlayfieldHeight),
                               .target_zoom = 1.0F,
                           });

        // Player entity spawned safely in front of the cottage in Village Square.
        player_entity_ = world.create_entity();
        sword_entity_ = world.create_entity();

        reg.emplace<wope::components::TagComponent>(player_entity_, "Player");
        reg.emplace<wope::components::TransformComponent>(
            player_entity_, wope::components::TransformComponent{
                                .position = {64.0F, 64.0F, 0.0F},
                            });
        reg.emplace<wope::components::VelocityComponent>(player_entity_);
        // Distinct bounding box #1: tight feet collider for smooth wall/tile navigation.
        reg.emplace<wope::components::WallColliderComponent>(
            player_entity_, wope::components::WallColliderComponent{
                                .bounds = {.offset = {3.0F, 8.0F}, .size = {10.0F, 7.0F}},
                                .corner_nudge = true,
                                .active = true,
                            });
        // Distinct bounding box #2: upper-body hurtbox for receiving damage from enemies/hazards.
        reg.emplace<wope::components::HurtboxComponent>(
            player_entity_, wope::components::HurtboxComponent{
                                .bounds = {.offset = {3.0F, 3.0F}, .size = {10.0F, 11.0F}},
                                .layer = wope::collision_layer::kPlayer,
                                .mask = wope::collision_layer::kEnemyAttack |
                                        wope::collision_layer::kHazard,
                                .active = true,
                            });
        reg.emplace<wope::components::SpriteComponent>(
            player_entity_, wope::components::SpriteComponent{
                                .texture = player_tex_,
                                .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                                .size = {16.0F, 16.0F},
                                .sort_layer = 10,
                            });
        reg.emplace<wope::components::SpriteAnimationComponent>(
            player_entity_, wope::components::SpriteAnimationComponent{
                                .current_frame = 0U,
                                .frame_count = 2U,
                                .frame_duration = 0.15F,
                                .timer = 0.0F,
                                .playing = false,
                                .loop = true,
                                .frame_width = 16,
                                .frame_height = 16,
                                .row = 0,
                            });
        reg.emplace<sandbox::PlayerControllerComponent>(
            player_entity_, sandbox::PlayerControllerComponent{
                                .move_speed = 64.0F,
                                .facing = sandbox::FacingDirection::Down,
                                .is_moving = false,
                            });
        reg.emplace<sandbox::PlayerActionComponent>(
            player_entity_, sandbox::PlayerActionComponent{
                                .sword_entity = sword_entity_,
                            });
        reg.emplace<sandbox::HealthComponent>(player_entity_, sandbox::HealthComponent{3, 3});
        reg.emplace<sandbox::DamageFeedbackComponent>(player_entity_);

        // Reusable sword slash entity (distinct HitboxComponent activated on Space / Z).
        reg.emplace<wope::components::TagComponent>(sword_entity_, "PlayerSword");
        reg.emplace<wope::components::TransformComponent>(sword_entity_);
        reg.emplace<wope::components::SpriteComponent>(
            sword_entity_, wope::components::SpriteComponent{
                               .texture = sword_tex_,
                               .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                               .size = {16.0F, 16.0F},
                               .sort_layer = 11,
                               .visible = false,
                           });
        reg.emplace<wope::components::HitboxComponent>(
            sword_entity_, wope::components::HitboxComponent{
                               .bounds = {.offset = {5.0F, 1.0F}, .size = {6.0F, 14.0F}},
                               .layer = wope::collision_layer::kPlayerAttack,
                               .mask = wope::collision_layer::kEnemy,
                               .damage = 1,
                               .knockback = 120.0F,
                               .owner = player_entity_,
                               .active = false,
                           });

        // Spawn patrolling Slime enemies across rooms (all clear of player spawn at 64, 64).
        spawn_slime(80.0F, 96.0F, sandbox::FacingDirection::Right);   // Village Square south-east
        spawn_slime(208.0F, 80.0F, sandbox::FacingDirection::Right);  // Lakeside Pond
        spawn_slime(112.0F, 192.0F, sandbox::FacingDirection::Up);    // Forest Clearing south-east

        // Spawn bigger 4-tile (2x2 = 32x32) Giant Slime mini-bosses.
        spawn_big_slime(112.0F, 64.0F, sandbox::FacingDirection::Right);  // Village Square east
        spawn_big_slime(80.0F, 160.0F, sandbox::FacingDirection::Down);   // Forest Clearing center
        spawn_big_slime(224.0F, 144.0F, sandbox::FacingDirection::Down);  // Stone Shrine courtyard

        // Spawn Floor Spikes hazards (Hitbox only, no WallCollider, so player can step onto them).
        spawn_spikes(32.0F, 80.0F);   // Village Square south-west grass
        spawn_spikes(272.0F, 192.0F); // Stone Shrine south-east

        // Spawn Heart pickups (TriggerCollider only).
        spawn_heart(192.0F, 48.0F);   // Lakeside path
        spawn_heart(48.0F, 208.0F);   // Forest clearing

        // Weather: global wind plus a cloud layer only visible when zoomed far out.
        const auto wind_entity = world.create_entity();
        reg.emplace<wope::components::TagComponent>(wind_entity, "WeatherWind");
        reg.emplace<sandbox::WindComponent>(
            wind_entity, sandbox::WindComponent{.direction = {1.0F, 0.25F}, .speed = 16.0F});

        constexpr std::array<std::array<wope::f32, 6>, 14> kClouds = {{
            {-260.0F, -180.0F, 0.0F, 1.0F, 0.52F, 0.22F},
            {-80.0F, -140.0F, 1.0F, 0.85F, 0.50F, 0.20F},
            {120.0F, -190.0F, 0.0F, 1.15F, 0.54F, 0.24F},
            {340.0F, -130.0F, 1.0F, 0.95F, 0.49F, 0.21F},
            {510.0F, -170.0F, 0.0F, 1.1F, 0.53F, 0.22F},
            {-220.0F, 20.0F, 1.0F, 1.05F, 0.51F, 0.23F},
            {-40.0F, 40.0F, 0.0F, 0.9F, 0.54F, 0.22F},
            {180.0F, -10.0F, 1.0F, 1.2F, 0.48F, 0.20F},
            {420.0F, 50.0F, 0.0F, 0.8F, 0.52F, 0.21F},
            {-150.0F, 210.0F, 0.0F, 1.15F, 0.50F, 0.23F},
            {60.0F, 240.0F, 1.0F, 0.75F, 0.53F, 0.22F},
            {260.0F, 190.0F, 0.0F, 1.0F, 0.49F, 0.24F},
            {480.0F, 260.0F, 1.0F, 1.25F, 0.51F, 0.20F},
            {150.0F, 390.0F, 0.0F, 0.95F, 0.54F, 0.22F},
        }};
        for (const auto& c : kClouds) {
            spawn_cloud(c[0], c[1], static_cast<wope::u32>(c[2]), c[3], c[4], c[5]);
        }

        // Register ECS systems in execution phases.
        world.add_system<sandbox::PlayerMovementSystem>(wope::ecs::SystemPhase::Update, input());
        world.add_system<sandbox::PlayerActionSystem>(wope::ecs::SystemPhase::Update, input());
        world.add_system<sandbox::EnemyAISystem>(wope::ecs::SystemPhase::Update, reg, events());
        world.add_system<wope::systems::CollisionSystem>(wope::ecs::SystemPhase::Update, events());
        world.add_system<sandbox::CombatSystem>(wope::ecs::SystemPhase::Update, reg, events());
        world.add_system<sandbox::CloudWindSystem>(wope::ecs::SystemPhase::Update);
        world.add_system<sandbox::ScreenCameraSystem>(wope::ecs::SystemPhase::Update, input());
        world.add_system<wope::systems::SpriteAnimationSystem>(wope::ecs::SystemPhase::Update);

        world.add_system<wope::systems::RenderSystem>(
            wope::ecs::SystemPhase::Render, renderer(),
            wope::Vec2{static_cast<wope::f32>(kScreenWidth),
                       static_cast<wope::f32>(kPlayfieldHeight)});
        debug_render_system_ =
            &world.add_system<wope::systems::ColliderDebugRenderSystem>(
                wope::ecs::SystemPhase::Render, renderer(),
                wope::Vec2{static_cast<wope::f32>(kScreenWidth),
                           static_cast<wope::f32>(kPlayfieldHeight)});

        scene_.on_load();
    }

    void on_update(wope::f32 dt) override {
        if (input().is_key_pressed(wope::KeyCode::Escape)) {
            quit();
            return;
        }

        if (input().is_key_pressed(wope::KeyCode::P)) {
            const auto& palettes = sandbox::get_palettes();
            palette_index_ = (palette_index_ + 1U) % palettes.size();
            world_canvas_ = renderer().create_render_target(
            kWorldCanvasWidth, kWorldCanvasHeight, wope::ScaleMode::PixelArt);
        hud_canvas_ = renderer().create_render_target(
            kScreenWidth, kHudHeight, wope::ScaleMode::PixelArt);

        load_palette_textures(palette_index_);
        }

        if ((input().is_key_pressed(wope::KeyCode::B) ||
             input().is_key_pressed(wope::KeyCode::F1)) &&
            debug_render_system_ != nullptr) {
            debug_render_system_->toggle();
        }

        scene_.world().run_phase(wope::ecs::SystemPhase::Update, dt);
    }

    void on_render() override {
        auto& reg = scene_.world().registry();
        const auto& palette = sandbox::get_palettes()[palette_index_];
        const auto cam = wope::components::resolve_primary_camera(reg);
        const auto canvas_frame = wope::components::compute_world_canvas_frame(
            cam.position,
            wope::Vec2{static_cast<wope::f32>(kScreenWidth),
                       static_cast<wope::f32>(kPlayfieldHeight)},
            cam.zoom);

        // Pass 1: Render tiles, sprites, and debug boxes 1:1 onto the shared world pixel grid.
        renderer().set_render_target(world_canvas_);
        renderer().clear(palette.shades[3]);
        scene_.world().run_phase(wope::ecs::SystemPhase::Render, 0.0F);

        // Pass 2: Render the unzoomed 160x16 Game Boy HUD onto its 1:1 canvas.
        renderer().set_render_target(hud_canvas_);
        render_gameboy_hud();

        // Pass 3: Present both canvases onto the aspect-preserving 160:144 window frame.
        renderer().set_render_target({});
        renderer().clear(palette.shades[3]);
        const wope::RectF frame = wope::compute_letterboxed_frame(
            renderer().output_size(),
            wope::Vec2{static_cast<wope::f32>(kScreenWidth),
                       static_cast<wope::f32>(kScreenHeight)},
            false);

        const wope::f32 playfield_h = std::round(
            frame.h * (static_cast<wope::f32>(kPlayfieldHeight) /
                       static_cast<wope::f32>(kScreenHeight)));
        const wope::RectF playfield_dst{frame.x, frame.y, frame.w, playfield_h};
        const wope::RectF hud_dst{frame.x, frame.y + playfield_h, frame.w, frame.h - playfield_h};

        renderer().draw_texture(world_canvas_, canvas_frame.canvas_src, playfield_dst);
        renderer().draw_texture(
            hud_canvas_,
            wope::RectF{0.0F, 0.0F, static_cast<wope::f32>(kScreenWidth),
                        static_cast<wope::f32>(kHudHeight)},
            hud_dst);
    }

    void on_shutdown() override {
        scene_.on_unload();
        release_textures();
        renderer().destroy_texture(world_canvas_);
        renderer().destroy_texture(hud_canvas_);
        world_canvas_ = {};
        hud_canvas_ = {};
    }

private:
    void spawn_slime(wope::f32 x, wope::f32 y, sandbox::FacingDirection initial_dir) {
        auto& world = scene_.world();
        auto& reg = world.registry();
        const auto enemy = world.create_entity();
        enemies_.push_back(enemy);

        reg.emplace<wope::components::TagComponent>(enemy, "Slime");
        reg.emplace<wope::components::TransformComponent>(
            enemy, wope::components::TransformComponent{.position = {x, y, 0.0F}});
        reg.emplace<wope::components::VelocityComponent>(enemy);
        reg.emplace<wope::components::WallColliderComponent>(
            enemy, wope::components::WallColliderComponent{
                       .bounds = {.offset = {2.0F, 7.0F}, .size = {12.0F, 7.0F}},
                       .corner_nudge = false,
                       .active = true,
                   });
        reg.emplace<wope::components::HurtboxComponent>(
            enemy, wope::components::HurtboxComponent{
                       .bounds = {.offset = {2.0F, 3.0F}, .size = {12.0F, 11.0F}},
                       .layer = wope::collision_layer::kEnemy,
                       .mask = wope::collision_layer::kPlayerAttack,
                       .active = true,
                   });
        reg.emplace<wope::components::HitboxComponent>(
            enemy, wope::components::HitboxComponent{
                       .bounds = {.offset = {3.0F, 5.0F}, .size = {10.0F, 8.0F}},
                       .layer = wope::collision_layer::kEnemyAttack,
                       .mask = wope::collision_layer::kPlayer,
                       .damage = 1,
                       .knockback = 120.0F,
                       .owner = enemy,
                       .active = true,
                   });
        reg.emplace<wope::components::SpriteComponent>(
            enemy, wope::components::SpriteComponent{
                       .texture = enemy_tex_,
                       .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                       .size = {16.0F, 16.0F},
                       .sort_layer = 9,
                   });
        reg.emplace<wope::components::SpriteAnimationComponent>(
            enemy, wope::components::SpriteAnimationComponent{
                       .current_frame = 0U,
                       .frame_count = 2U,
                       .frame_duration = 0.25F,
                       .timer = 0.0F,
                       .playing = true,
                       .loop = true,
                       .frame_width = 16,
                       .frame_height = 16,
                       .row = 0,
                   });
        reg.emplace<sandbox::EnemyAIComponent>(
            enemy, sandbox::EnemyAIComponent{
                       .move_speed = 26.0F,
                       .direction = initial_dir,
                   });
        reg.emplace<sandbox::HealthComponent>(enemy, sandbox::HealthComponent{2, 2});
        reg.emplace<sandbox::DamageFeedbackComponent>(
            enemy, sandbox::DamageFeedbackComponent{.invuln_duration = 0.25F});
    }

    void spawn_big_slime(wope::f32 x, wope::f32 y, sandbox::FacingDirection initial_dir) {
        auto& world = scene_.world();
        auto& reg = world.registry();
        const auto enemy = world.create_entity();
        big_enemies_.push_back(enemy);

        reg.emplace<wope::components::TagComponent>(enemy, "GiantSlime");
        reg.emplace<wope::components::TransformComponent>(
            enemy, wope::components::TransformComponent{.position = {x, y, 0.0F}});
        reg.emplace<wope::components::VelocityComponent>(enemy);
        reg.emplace<wope::components::WallColliderComponent>(
            enemy, wope::components::WallColliderComponent{
                       .bounds = {.offset = {4.0F, 14.0F}, .size = {24.0F, 15.0F}},
                       .corner_nudge = false,
                       .active = true,
                   });
        reg.emplace<wope::components::HurtboxComponent>(
            enemy, wope::components::HurtboxComponent{
                       .bounds = {.offset = {3.0F, 6.0F}, .size = {26.0F, 23.0F}},
                       .layer = wope::collision_layer::kEnemy,
                       .mask = wope::collision_layer::kPlayerAttack,
                       .active = true,
                   });
        reg.emplace<wope::components::HitboxComponent>(
            enemy, wope::components::HitboxComponent{
                       .bounds = {.offset = {5.0F, 10.0F}, .size = {22.0F, 18.0F}},
                       .layer = wope::collision_layer::kEnemyAttack,
                       .mask = wope::collision_layer::kPlayer,
                       .damage = 1,
                       .knockback = 155.0F,
                       .owner = enemy,
                       .active = true,
                   });
        reg.emplace<wope::components::SpriteComponent>(
            enemy, wope::components::SpriteComponent{
                       .texture = big_enemy_tex_,
                       .source_rect = {0.0F, 0.0F, 32.0F, 32.0F},
                       .size = {32.0F, 32.0F},
                       .sort_layer = 9,
                   });
        reg.emplace<wope::components::SpriteAnimationComponent>(
            enemy, wope::components::SpriteAnimationComponent{
                       .current_frame = 0U,
                       .frame_count = 2U,
                       .frame_duration = 0.32F,
                       .timer = 0.0F,
                       .playing = true,
                       .loop = true,
                       .frame_width = 32,
                       .frame_height = 32,
                       .row = 0,
                   });
        reg.emplace<sandbox::EnemyAIComponent>(
            enemy, sandbox::EnemyAIComponent{
                       .move_speed = 18.0F,
                       .direction = initial_dir,
                       .turn_timer = 2.0F,
                       .turn_interval = 2.4F,
                   });
        reg.emplace<sandbox::HealthComponent>(enemy, sandbox::HealthComponent{5, 5});
        reg.emplace<sandbox::DamageFeedbackComponent>(
            enemy, sandbox::DamageFeedbackComponent{
                       .invuln_duration = 0.28F,
                       .knockback_scale = 0.45F,
                   });
    }

    void spawn_spikes(wope::f32 x, wope::f32 y) {
        auto& world = scene_.world();
        auto& reg = world.registry();
        const auto spikes = world.create_entity();
        spikes_.push_back(spikes);

        reg.emplace<wope::components::TagComponent>(spikes, "FloorSpikes");
        reg.emplace<wope::components::TransformComponent>(
            spikes, wope::components::TransformComponent{.position = {x, y, 0.0F}});
        reg.emplace<wope::components::SpriteComponent>(
            spikes, wope::components::SpriteComponent{
                       .texture = spikes_tex_,
                       .source_rect = {0.0F, 0.0F, 16.0F, 16.0F},
                       .size = {16.0F, 16.0F},
                       .sort_layer = 1,
                   });
        reg.emplace<wope::components::HitboxComponent>(
            spikes, wope::components::HitboxComponent{
                        .bounds = {.offset = {2.0F, 2.0F}, .size = {12.0F, 12.0F}},
                        .layer = wope::collision_layer::kHazard,
                        .mask = wope::collision_layer::kPlayer,
                        .damage = 1,
                        .knockback = 115.0F,
                        .owner = spikes,
                        .active = true,
                    });
    }

    void spawn_heart(wope::f32 x, wope::f32 y) {
        auto& world = scene_.world();
        auto& reg = world.registry();
        const auto heart = world.create_entity();
        hearts_.push_back(heart);

        reg.emplace<wope::components::TagComponent>(heart, "HeartPickup");
        reg.emplace<wope::components::TransformComponent>(
            heart, wope::components::TransformComponent{.position = {x, y, 0.0F}});
        reg.emplace<wope::components::SpriteComponent>(
            heart, wope::components::SpriteComponent{
                       .texture = heart_tex_,
                       .source_rect = {0.0F, 0.0F, 8.0F, 8.0F},
                       .size = {8.0F, 8.0F},
                       .sort_layer = 5,
                   });
        reg.emplace<wope::components::TriggerColliderComponent>(
            heart, wope::components::TriggerColliderComponent{
                       .bounds = {.offset = {0.0F, 0.0F}, .size = {8.0F, 8.0F}},
                       .layer = wope::collision_layer::kTrigger,
                       .mask = wope::collision_layer::kPlayer,
                       .active = true,
                   });
        reg.emplace<sandbox::HeartPickupComponent>(heart, sandbox::HeartPickupComponent{1});
    }

    void spawn_cloud(wope::f32 x, wope::f32 y, wope::u32 variant, wope::f32 speed_mult,
                     wope::f32 max_zoom, wope::f32 fade_margin) {
        auto& world = scene_.world();
        auto& reg = world.registry();
        const auto cloud = world.create_entity();
        clouds_.push_back(cloud);

        reg.emplace<wope::components::TagComponent>(cloud, "Cloud");
        reg.emplace<wope::components::TransformComponent>(
            cloud, wope::components::TransformComponent{.position = {x, y, 0.0F}});
        reg.emplace<wope::components::SpriteComponent>(
            cloud, wope::components::SpriteComponent{
                       .texture = cloud_tex_,
                       .source_rect = {static_cast<wope::f32>(variant * sandbox::kCloudWidth),
                                       0.0F, static_cast<wope::f32>(sandbox::kCloudWidth),
                                       static_cast<wope::f32>(sandbox::kCloudHeight)},
                       .size = {static_cast<wope::f32>(sandbox::kCloudWidth),
                                static_cast<wope::f32>(sandbox::kCloudHeight)},
                       .sort_layer = 100,
                   });
        reg.emplace<wope::components::ZoomVisibilityComponent>(
            cloud, wope::components::ZoomVisibilityComponent{
                       .min_zoom = 0.0F, .max_zoom = max_zoom, .fade_margin = fade_margin});
        reg.emplace<sandbox::CloudComponent>(
            cloud, sandbox::CloudComponent{.variant = variant, .speed_multiplier = speed_mult});
    }

    void release_textures() {
        renderer().destroy_texture(tileset_tex_);
        renderer().destroy_texture(player_tex_);
        renderer().destroy_texture(sword_tex_);
        renderer().destroy_texture(enemy_tex_);
        renderer().destroy_texture(big_enemy_tex_);
        renderer().destroy_texture(spikes_tex_);
        renderer().destroy_texture(heart_tex_);
        renderer().destroy_texture(heart_empty_tex_);
        renderer().destroy_texture(mini_sword_tex_);
        renderer().destroy_texture(cloud_tex_);
        tileset_tex_ = {};
        player_tex_ = {};
        sword_tex_ = {};
        enemy_tex_ = {};
        big_enemy_tex_ = {};
        spikes_tex_ = {};
        heart_tex_ = {};
        heart_empty_tex_ = {};
        mini_sword_tex_ = {};
        cloud_tex_ = {};
    }

    void load_palette_textures(wope::usize index) {
        release_textures();

        const auto& palette = sandbox::get_palettes()[index];
        renderer().set_clear_color(palette.shades[3]);

        const auto tileset_rgba = sandbox::build_tileset_rgba(palette);
        tileset_tex_ = renderer().create_texture_rgba(
            sandbox::kTilesetWidth, sandbox::kTilesetHeight, tileset_rgba.data(),
            wope::TextureAlphaMode::Opaque);

        const auto player_rgba = sandbox::build_player_sheet_rgba(palette);
        player_tex_ = renderer().create_texture_rgba(
            sandbox::kPlayerSheetWidth, sandbox::kPlayerSheetHeight, player_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto sword_rgba = sandbox::build_sword_sheet_rgba(palette);
        sword_tex_ = renderer().create_texture_rgba(
            sandbox::kSwordSheetWidth, sandbox::kSwordSheetHeight, sword_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto enemy_rgba = sandbox::build_enemy_sheet_rgba(palette);
        enemy_tex_ = renderer().create_texture_rgba(
            sandbox::kEnemySheetWidth, sandbox::kEnemySheetHeight, enemy_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto big_enemy_rgba = sandbox::build_big_enemy_sheet_rgba(palette);
        big_enemy_tex_ = renderer().create_texture_rgba(
            sandbox::kBigEnemySheetWidth, sandbox::kBigEnemySheetHeight, big_enemy_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto spikes_rgba = sandbox::build_spikes_rgba(palette);
        spikes_tex_ = renderer().create_texture_rgba(sandbox::kTileSize, sandbox::kTileSize,
                                                     spikes_rgba.data(),
                                                     wope::TextureAlphaMode::Cutout);

        const auto heart_rgba = sandbox::build_heart_icon_rgba(palette);
        heart_tex_ = renderer().create_texture_rgba(sandbox::kHeartSize, sandbox::kHeartSize,
                                                    heart_rgba.data(),
                                                    wope::TextureAlphaMode::Cutout);

        const auto heart_empty_rgba = sandbox::build_heart_empty_rgba(palette);
        heart_empty_tex_ = renderer().create_texture_rgba(
            sandbox::kHeartSize, sandbox::kHeartSize, heart_empty_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto mini_sword_rgba = sandbox::build_mini_sword_rgba(palette);
        mini_sword_tex_ = renderer().create_texture_rgba(
            sandbox::kHeartSize, sandbox::kHeartSize, mini_sword_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        const auto cloud_rgba = sandbox::build_cloud_sheet_rgba(palette);
        cloud_tex_ = renderer().create_texture_rgba(
            sandbox::kCloudSheetWidth, sandbox::kCloudSheetHeight, cloud_rgba.data(),
            wope::TextureAlphaMode::Cutout);

        auto& reg = scene_.world().registry();
        if (reg.valid(tilemap_entity_)) {
            reg.get<wope::components::TilemapComponent>(tilemap_entity_).tileset = tileset_tex_;
        }
        if (reg.valid(player_entity_)) {
            reg.get<wope::components::SpriteComponent>(player_entity_).texture = player_tex_;
        }
        if (reg.valid(sword_entity_)) {
            reg.get<wope::components::SpriteComponent>(sword_entity_).texture = sword_tex_;
        }
        for (const auto e : enemies_) {
            if (reg.valid(e)) {
                reg.get<wope::components::SpriteComponent>(e).texture = enemy_tex_;
            }
        }
        for (const auto e : big_enemies_) {
            if (reg.valid(e)) {
                reg.get<wope::components::SpriteComponent>(e).texture = big_enemy_tex_;
            }
        }
        for (const auto s : spikes_) {
            if (reg.valid(s)) {
                reg.get<wope::components::SpriteComponent>(s).texture = spikes_tex_;
            }
        }
        for (const auto h : hearts_) {
            if (reg.valid(h)) {
                reg.get<wope::components::SpriteComponent>(h).texture = heart_tex_;
            }
        }
        for (const auto c : clouds_) {
            if (reg.valid(c)) {
                reg.get<wope::components::SpriteComponent>(c).texture = cloud_tex_;
            }
        }
    }

    void render_gameboy_hud() {
        const auto& palette = sandbox::get_palettes()[palette_index_];
        const wope::f32 hud_y = 0.0F;
        const wope::f32 hud_w = static_cast<wope::f32>(kScreenWidth);

        // Classic 16px bottom HUD strip separated by a 2px dark divider.
        renderer().draw_rect_filled({0.0F, hud_y, hud_w, 16.0F}, palette.shades[0]);
        renderer().draw_rect_filled({0.0F, hud_y, hud_w, 2.0F}, palette.shades[3]);

        // B (empty) and A (sword) item slot frames on the left.
        draw_item_box(6.0F, hud_y + 3.0F, palette, wope::TextureHandle{});
        draw_item_box(30.0F, hud_y + 3.0F, palette, mini_sword_tex_);

        // Live full & empty hearts on the right.
        wope::i32 hp = 3;
        wope::i32 max_hp = 3;
        auto& reg = scene_.world().registry();
        if (reg.valid(player_entity_) && reg.all_of<sandbox::HealthComponent>(player_entity_)) {
            const auto& health = reg.get<sandbox::HealthComponent>(player_entity_);
            hp = health.current;
            max_hp = health.max;
        }

        const wope::RectF src{0.0F, 0.0F, 8.0F, 8.0F};
        for (wope::i32 i = 0; i < max_hp; ++i) {
            const wope::f32 hx = 124.0F + static_cast<wope::f32>(i * 10);
            const auto tex = (i < hp) ? heart_tex_ : heart_empty_tex_;
            if (tex.valid()) {
                renderer().draw_texture(tex, src, {hx, hud_y + 5.0F, 8.0F, 8.0F});
            }
        }
    }

    void draw_item_box(wope::f32 x, wope::f32 y, const sandbox::GbPalette& palette,
                       wope::TextureHandle icon) {
        renderer().draw_rect_filled({x, y, 20.0F, 11.0F}, palette.shades[3]);
        renderer().draw_rect_filled({x + 1.0F, y + 1.0F, 18.0F, 9.0F}, palette.shades[0]);
        renderer().draw_rect_filled({x + 2.0F, y + 2.0F, 5.0F, 7.0F}, palette.shades[2]);
        if (icon.valid()) {
            renderer().draw_texture(icon, {0.0F, 0.0F, 8.0F, 8.0F},
                                    {x + 9.0F, y + 2.0F, 8.0F, 8.0F});
        }
    }

    wope::Scene scene_{"Koholint Overworld"};
    wope::ecs::Entity tilemap_entity_{entt::null};
    wope::ecs::Entity player_entity_{entt::null};
    wope::ecs::Entity sword_entity_{entt::null};
    std::vector<wope::ecs::Entity> enemies_{};
    std::vector<wope::ecs::Entity> big_enemies_{};
    std::vector<wope::ecs::Entity> spikes_{};
    std::vector<wope::ecs::Entity> hearts_{};
    std::vector<wope::ecs::Entity> clouds_{};
    wope::systems::ColliderDebugRenderSystem* debug_render_system_{nullptr};

    wope::TextureHandle world_canvas_{};
    wope::TextureHandle hud_canvas_{};
    wope::TextureHandle tileset_tex_{};
    wope::TextureHandle player_tex_{};
    wope::TextureHandle sword_tex_{};
    wope::TextureHandle enemy_tex_{};
    wope::TextureHandle big_enemy_tex_{};
    wope::TextureHandle spikes_tex_{};
    wope::TextureHandle heart_tex_{};
    wope::TextureHandle heart_empty_tex_{};
    wope::TextureHandle mini_sword_tex_{};
    wope::TextureHandle cloud_tex_{};
    wope::usize palette_index_{0U};
};

int main() {
    SandboxApp app{};
    return app.run();
}
