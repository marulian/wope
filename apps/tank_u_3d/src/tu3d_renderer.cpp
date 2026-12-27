#include "tu3d_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <entt/entity/registry.hpp>

#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"

namespace tank_u_3d {

namespace {

inline constexpr wope::usize kMaxParticles3D = 220U;

[[nodiscard]] constexpr wope::OrbitCameraPreset3D preset_params(CameraPreset preset) noexcept {
    switch (preset) {
        case CameraPreset::Tactical3D:
            return {.pitch_deg = 61.0F,
                    .yaw_deg = 0.0F,
                    .distance = 40.5F,
                    .fov_deg = 40.0F,
                    .follow_weight = 0.08F,
                    .near_z = 2.0F,
                    .far_z = 140.0F};
        case CameraPreset::ClassicHigh:
            return {.pitch_deg = 74.0F,
                    .yaw_deg = 0.0F,
                    .distance = 46.5F,
                    .fov_deg = 34.0F,
                    .follow_weight = 0.0F,
                    .near_z = 2.0F,
                    .far_z = 140.0F};
        case CameraPreset::ActionTilt:
            return {.pitch_deg = 48.0F,
                    .yaw_deg = 0.0F,
                    .distance = 35.0F,
                    .fov_deg = 44.0F,
                    .follow_weight = 0.26F,
                    .near_z = 2.0F,
                    .far_z = 140.0F};
        default:
            return {.pitch_deg = 61.0F,
                    .yaw_deg = 0.0F,
                    .distance = 40.5F,
                    .fov_deg = 40.0F,
                    .follow_weight = 0.08F,
                    .near_z = 2.0F,
                    .far_z = 140.0F};
    }
}

[[nodiscard]] const TankMeshParts& select_tank_mesh(const Assets3D& assets,
                                                    const TankComponent& tank) noexcept {
    if (tank.is_player) {
        return assets.player_tanks[std::min(tank.power_tier, 3U)];
    }
    switch (tank.kind) {
        case TankKind::Fast:
            return assets.fast_enemy;
        case TankKind::Power:
            return assets.power_enemy;
        case TankKind::Armor:
            return assets.armor_enemy;
        default:
            return assets.basic_enemy;
    }
}

}  // namespace

void TankU3DRenderer::initialize(wope::u32 viewport_width, wope::u32 viewport_height) {
    rasterizer_.resize(viewport_width, viewport_height);
    assets_.build();
    terrain_built_ = false;
    cached_map_revision_ = 0U;
    particles_.set_capacity(kMaxParticles3D);
    particles_.clear();
    tank_world_positions_.clear();
    tank_world_positions_.reserve(16U);

    camera_rig_.set_anchor_focus({13.0F, 0.0F, 13.7F});
    camera_rig_.set_target_preset(preset_params(camera_preset_));
    camera_rig_.set_blend_speed(7.5F);
    camera_rig_.set_shake_params(0.65F, 1.9F);
    camera_rig_.snap_to_target();
}

void TankU3DRenderer::set_camera_preset(CameraPreset preset) noexcept {
    camera_preset_ = preset;
    camera_rig_.set_target_preset(preset_params(camera_preset_));
}

void TankU3DRenderer::cycle_camera_preset() noexcept {
    const wope::u8 next =
        static_cast<wope::u8>((static_cast<wope::u8>(camera_preset_) + 1U) %
                              static_cast<wope::u8>(CameraPreset::Count));
    set_camera_preset(static_cast<CameraPreset>(next));
}

void TankU3DRenderer::clear_fx() noexcept {
    particles_.clear();
    camera_rig_.clear_trauma();
}

void TankU3DRenderer::consume_sim_events(std::span<const SimEvent> events) {
    const auto burst = [&](wope::Vec3 origin, wope::Color c0, wope::Color c1, wope::u32 count,
                           wope::f32 speed, wope::f32 size, bool unlit) {
        particles_.emit_burst(wope::fx::ParticleBurstParams3D{
            .origin = origin,
            .color_a = c0,
            .color_b = c1,
            .count = count,
            .speed = speed,
            .size = size,
            .min_life = 0.35F,
            .max_life = 0.70F,
            .gravity = unlit ? 4.0F : 16.0F,
            .unlit = unlit,
        });
    };

    for (const auto& ev : events) {
        const wope::Vec3 wpos = sim_to_world_pos(ev.sim_pos.x, ev.sim_pos.y, 0.65F);
        switch (ev.kind) {
            case SimEventKind::TankFired:
                burst(wpos, kColGoldLight, kColOrange, 4U, 2.8F, 0.16F, true);
                break;
            case SimEventKind::BrickDestroyed:
                burst(wpos, wope::Color{194U, 78U, 38U, 255U}, wope::Color{138U, 48U, 22U, 255U},
                      10U, 4.8F, 0.24F, false);
                camera_rig_.add_trauma(0.14F);
                break;
            case SimEventKind::SteelHit:
                burst(wpos, kColWhite, kColCyan, 6U, 5.2F, 0.14F, true);
                break;
            case SimEventKind::SteelDestroyed:
                burst(wpos, kColSilver, kColCyan, 12U, 5.8F, 0.24F, false);
                camera_rig_.add_trauma(0.28F);
                break;
            case SimEventKind::TankHit:
                burst(wpos, kColOrange, kColWhite, 7U, 4.5F, 0.18F, true);
                camera_rig_.add_trauma(0.18F);
                break;
            case SimEventKind::TankDestroyed:
                burst(wpos, kColOrange, kColRed, 14U, 6.2F, 0.28F, true);
                burst(wpos + wope::Vec3{0.0F, 0.2F, 0.0F}, wope::Color{76U, 74U, 80U, 255U},
                      wope::Color{44U, 42U, 48U, 255U}, 8U, 3.6F, 0.34F, false);
                camera_rig_.add_trauma(ev.is_player ? 0.65F : 0.42F);
                break;
            case SimEventKind::EagleDestroyed:
                burst(wpos, kColGoldLight, kColRed, 28U, 7.6F, 0.34F, true);
                camera_rig_.add_trauma(1.0F);
                break;
            case SimEventKind::PowerUpCollected:
                burst(wpos, kColGoldLight, kColCyan, 12U, 4.6F, 0.20F, true);
                break;
            default:
                break;
        }
    }
}

void TankU3DRenderer::update(wope::f32 dt, const entt::registry& registry,
                             const TankU3DStateComponent& state) {
    const wope::f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
    anim_time_ += safe_dt;

    wope::Vec3 follow_world{};
    const wope::Vec3* follow_ptr = nullptr;
    const entt::entity local_e = state.player_entities[state.local_player_index % kMaxPlayers];
    if (local_e != entt::null && registry.valid(local_e) &&
        registry.all_of<wope::components::TransformComponent>(local_e)) {
        const auto& tf = registry.get<wope::components::TransformComponent>(local_e);
        follow_world = sim_to_world_pos(tf.position.x + 8.0F, tf.position.y + 8.0F);
        follow_ptr = &follow_world;
    }

    camera_rig_.update(safe_dt, follow_ptr);
    particles_.update(safe_dt);
}

void TankU3DRenderer::rebuild_terrain_if_needed(const entt::registry& registry,
                                                const TankU3DStateComponent& state) {
    if (terrain_built_ && cached_map_revision_ == state.map_revision) {
        return;
    }
    if (state.tilemap_entity == entt::null || !registry.valid(state.tilemap_entity) ||
        !registry.all_of<wope::components::TilemapComponent>(state.tilemap_entity)) {
        return;
    }
    const auto& map = registry.get<wope::components::TilemapComponent>(state.tilemap_entity);
    terrain_meshes_ = build_terrain_meshes(map);
    cached_map_revision_ = state.map_revision;
    terrain_built_ = true;
}

void TankU3DRenderer::render(const entt::registry& registry, const TankU3DStateComponent& state) {
    rebuild_terrain_if_needed(registry, state);

    const StageTheme3D theme = stage_theme(state.stage_index);
    rasterizer_.set_camera(camera_rig_.build_camera());
    rasterizer_.set_light(theme.light);
    rasterizer_.clear_vertical_gradient(theme.sky_top, theme.sky_bottom);

    // 1. Battlefield terrain layers.
    if (!terrain_meshes_.floor.empty()) {
        rasterizer_.draw_mesh(terrain_meshes_.floor, wope::DrawParams3D{
                                                         .texture = assets_.ground_tex.view(),
                                                         .tint = theme.ground_tint,
                                                     });
    }
    if (!terrain_meshes_.spawn_pads.empty()) {
        rasterizer_.draw_mesh(terrain_meshes_.spawn_pads, wope::DrawParams3D{
                                                              .depth_bias = -0.0002F,
                                                          });
    }
    if (!terrain_meshes_.water_banks.empty()) {
        rasterizer_.draw_mesh(terrain_meshes_.water_banks, wope::DrawParams3D{
                                                               .texture = assets_.bank_tex.view(),
                                                           });
    }
    if (!terrain_meshes_.water_surface.empty()) {
        const wope::u32 water_frame = static_cast<wope::u32>(anim_time_ * 3.2F) % 3U;
        rasterizer_.draw_mesh(terrain_meshes_.water_surface,
                              wope::DrawParams3D{
                                  .texture = assets_.water_tex[water_frame].view(),
                                  .specular_strength = 0.28F,
                                  .shininess = 18.0F,
                              });
    }
    if (!terrain_meshes_.ice.empty()) {
        rasterizer_.draw_mesh(terrain_meshes_.ice, wope::DrawParams3D{
                                                       .texture = assets_.ice_tex.view(),
                                                       .specular_strength = 0.45F,
                                                       .shininess = 24.0F,
                                                   });
    }
    if (!terrain_meshes_.perimeter.empty()) {
        rasterizer_.draw_mesh(terrain_meshes_.perimeter, wope::DrawParams3D{
                                                             .texture = assets_.bank_tex.view(),
                                                             .tint = theme.border_tint,
                                                             .specular_strength = 0.14F,
                                                             .shininess = 12.0F,
                                                         });
    }
    if (!terrain_meshes_.bricks.empty()) {
        rasterizer_.draw_mesh(terrain_meshes_.bricks, wope::DrawParams3D{
                                                          .texture = assets_.brick_tex.view(),
                                                          .tint = theme.brick_tint,
                                                      });
    }
    if (!terrain_meshes_.steel.empty()) {
        rasterizer_.draw_mesh(terrain_meshes_.steel, wope::DrawParams3D{
                                                         .texture = assets_.steel_tex.view(),
                                                         .tint = theme.steel_tint,
                                                         .specular_strength = 0.35F,
                                                         .shininess = 20.0F,
                                                     });
    }

    // 2. Eagle HQ 3D Monument.
    if (state.eagle_entity != entt::null && registry.valid(state.eagle_entity) &&
        registry.all_of<EagleComponent, wope::components::TransformComponent>(state.eagle_entity)) {
        const auto& eagle = registry.get<EagleComponent>(state.eagle_entity);
        const auto& etf = registry.get<wope::components::TransformComponent>(state.eagle_entity);
        const wope::Vec3 epos = sim_to_world_pos(etf.position.x + 8.0F, etf.position.y + 8.0F);
        rasterizer_.draw_contact_shadow(epos, 2.05F, 2.05F, kColBlack);
        const wope::Mat4 em = wope::mat4_translation(epos);
        rasterizer_.draw_mesh(eagle.destroyed ? assets_.eagle_dead : assets_.eagle_alive,
                              wope::DrawParams3D{
                                  .model = em,
                                  .specular_strength = eagle.destroyed ? 0.05F : 0.40F,
                                  .shininess = 22.0F,
                              });
    }

    // 3. Tanks (collect positions too so canopies overhead can gently dither when a tank hides beneath).
    tank_world_positions_.clear();
    auto tank_view = registry.view<const TankComponent, const wope::components::TransformComponent>();
    for (auto entity : tank_view) {
        const auto& tank = tank_view.get<const TankComponent>(entity);
        if (!tank.alive) {
            continue;
        }
        const auto& tf = tank_view.get<const wope::components::TransformComponent>(entity);
        const wope::Vec3 wpos = sim_to_world_pos(tf.position.x + 8.0F, tf.position.y + 8.0F);
        tank_world_positions_.push_back(wpos);

        rasterizer_.draw_contact_shadow(wpos, 1.95F, 1.95F, kColBlack);

        const TankMeshParts& mesh = select_tank_mesh(assets_, tank);
        const TankPalette3D pal = tank_palette_for(tank);
        const wope::f32 yaw = direction_to_yaw(tank.facing);
        const wope::f32 bob_y = (tank.anim_frame & 1U) != 0U ? 0.025F : 0.0F;
        const wope::Mat4 base_mat =
            wope::mat4_translation({wpos.x, bob_y, wpos.z}) * wope::mat4_rotation_y(yaw);

        // Animated treads.
        rasterizer_.draw_mesh(mesh.treads,
                              wope::DrawParams3D{
                                  .model = base_mat,
                                  .texture = assets_.tread_tex[tank.anim_frame & 1U].view(),
                                  .tint = wope::Color{236U, 238U, 244U, 255U},
                              });
        // Armored hull.
        rasterizer_.draw_mesh(mesh.hull, wope::DrawParams3D{
                                             .model = base_mat,
                                             .tint = pal.primary,
                                             .specular_strength = 0.22F,
                                             .shininess = 16.0F,
                                         });
        // Turret cupola (slightly brighter highlight tint).
        rasterizer_.draw_mesh(mesh.turret, wope::DrawParams3D{
                                               .model = base_mat,
                                               .tint = pal.highlight,
                                               .specular_strength = 0.30F,
                                               .shininess = 20.0F,
                                           });
        // Cannon barrel with recoil kickback along local +Z!
        const wope::f32 recoil_t = std::clamp(tank.recoil_timer / 0.14F, 0.0F, 1.0F);
        const wope::Mat4 barrel_mat =
            base_mat * wope::mat4_translation({0.0F, 0.0F, recoil_t * 0.24F});
        rasterizer_.draw_mesh(mesh.barrel, wope::DrawParams3D{
                                               .model = barrel_mat,
                                               .tint = pal.highlight,
                                               .specular_strength = 0.35F,
                                               .shininess = 24.0F,
                                           });

        // Subtle player beacon gem on top of turret in co-op so each player pops unmistakably.
        if (tank.is_player && state.active_player_count > 1U) {
            const wope::Mat4 gem_m =
                wope::mat4_translation({wpos.x, 1.18F + std::sin(anim_time_ * 6.0F) * 0.06F, wpos.z}) *
                wope::mat4_rotation_y(anim_time_ * 2.5F) * wope::mat4_scale({0.26F, 0.26F, 0.26F});
            rasterizer_.draw_mesh(assets_.player_gem,
                                  wope::DrawParams3D{
                                      .model = gem_m,
                                      .tint = player_accent_color(tank.player_index),
                                      .unlit = true,
                                  });
        }

        if (debug_wireframes_) {
            const wope::Vec3 bmin = sim_to_world_pos(tf.position.x + 1.0F, tf.position.y + 1.0F, 0.0F);
            const wope::Vec3 bmax = sim_to_world_pos(tf.position.x + 15.0F, tf.position.y + 15.0F, 1.05F);
            rasterizer_.draw_aabb_wireframe(bmin, bmax, tank.is_player ? kColGreen : kColRed);
        }
    }

    // 4. Bullets / 3D Tracer Shells.
    auto bullet_view = registry.view<const BulletComponent, const wope::components::TransformComponent>();
    for (auto entity : bullet_view) {
        const auto& b = bullet_view.get<const BulletComponent>(entity);
        if (!b.alive) {
            continue;
        }
        const auto& tf = bullet_view.get<const wope::components::TransformComponent>(entity);
        const wope::Vec3 wpos = sim_to_world_pos(tf.position.x + 2.0F, tf.position.y + 2.0F, 0.72F);
        rasterizer_.draw_contact_shadow({wpos.x, 0.0F, wpos.z}, 0.36F, 0.36F, kColBlack);
        const wope::Mat4 bm =
            wope::mat4_translation(wpos) * wope::mat4_rotation_y(direction_to_yaw(b.dir));
        rasterizer_.draw_mesh(b.steel_piercing ? assets_.bullet_piercing : assets_.bullet_shell,
                              wope::DrawParams3D{
                                  .model = bm,
                                  .unlit = true,
                              });
    }

    // 5. Spawn Stars (spinning pulsing 3D golden crystal beacons).
    auto sp_view = registry.view<const SpawnEffectComponent, const wope::components::TransformComponent>();
    for (auto entity : sp_view) {
        const auto& sp = sp_view.get<const SpawnEffectComponent>(entity);
        const auto& tf = sp_view.get<const wope::components::TransformComponent>(entity);
        const wope::Vec3 wpos = sim_to_world_pos(tf.position.x + 8.0F, tf.position.y + 8.0F, 0.70F);
        const wope::f32 pulse = 0.60F + 0.45F * std::sin(sp.timer * 18.0F);
        const wope::Mat4 sm = wope::mat4_translation(wpos) *
                              wope::mat4_rotation_y(sp.timer * 8.0F) *
                              wope::mat4_rotation_x(sp.timer * 4.5F) *
                              wope::mat4_scale({pulse, pulse, pulse});
        const wope::Color scol = sp.is_player ? player_accent_color(sp.player_index) : kColGoldLight;
        rasterizer_.draw_mesh(assets_.spawn_star, wope::DrawParams3D{
                                                      .model = sm,
                                                      .tint = scol,
                                                      .unlit = true,
                                                  });
    }

    // 6. Power-Ups (3D rotating emblem on glowing beacon pedestal).
    auto pu_view = registry.view<const PowerUpComponent, const wope::components::TransformComponent>();
    for (auto entity : pu_view) {
        const auto& pu = pu_view.get<const PowerUpComponent>(entity);
        // Flash warning in the final 3 seconds before despawn.
        if (pu.lifetime < 3.0F && (static_cast<int>(pu.blink_timer * 10.0F) % 2 == 1)) {
            continue;
        }
        const auto& tf = pu_view.get<const wope::components::TransformComponent>(entity);
        const wope::Vec3 wpos = sim_to_world_pos(tf.position.x + 8.0F, tf.position.y + 8.0F, 0.0F);
        rasterizer_.draw_contact_shadow(wpos, 1.40F, 1.40F, kColBlack);

        rasterizer_.draw_mesh(assets_.powerup_pedestal,
                              wope::DrawParams3D{.model = wope::mat4_translation(wpos)});

        const wope::f32 bob =
            0.78F + 0.16F * std::sin(anim_time_ * 5.0F + static_cast<wope::f32>(pu.sim_id));
        const wope::Mat4 icon_m = wope::mat4_translation({wpos.x, bob, wpos.z}) *
                                  wope::mat4_rotation_y(anim_time_ * 2.6F);
        const wope::usize kind_idx =
            std::min<wope::usize>(static_cast<wope::usize>(pu.kind),
                                  static_cast<wope::usize>(PowerUpKind::Count) - 1U);
        rasterizer_.draw_mesh(assets_.powerup_icons[kind_idx],
                              wope::DrawParams3D{
                                  .model = icon_m,
                                  .specular_strength = 0.42F,
                                  .shininess = 24.0F,
                              });
    }

    // 7. 3D Explosions (layered multi-lobe 3D fireballs with blazing raised core).
    auto exp_view = registry.view<const ExplosionComponent, const wope::components::TransformComponent>();
    for (auto entity : exp_view) {
        const auto& exp = exp_view.get<const ExplosionComponent>(entity);
        const auto& tf = exp_view.get<const wope::components::TransformComponent>(entity);
        const wope::f32 half = static_cast<wope::f32>(kExplosionSize) * 0.5F;
        const wope::Vec3 wpos =
            sim_to_world_pos(tf.position.x + half, tf.position.y + half, 0.70F);
        const wope::f32 t = std::clamp(exp.timer / std::max(0.01F, exp.duration), 0.0F, 1.0F);
        const wope::f32 max_r = exp.large ? 1.55F : 0.85F;
        const wope::f32 s = max_r * (0.40F + 0.78F * std::sin(t * wope::kPi));

        const wope::Mat4 outer_m = wope::mat4_translation(wpos) *
                                   wope::mat4_rotation_y(t * 4.5F) *
                                   wope::mat4_scale({s, s, s});
        const wope::Color outer_tint =
            (t < 0.60F) ? wope::Color{255U, 245U, 232U, 255U}
                        : wope::Color{226U, 150U, 128U, 255U};
        rasterizer_.draw_mesh(assets_.explosion_outer, wope::DrawParams3D{
                                                           .model = outer_m,
                                                           .tint = outer_tint,
                                                           .unlit = false,
                                                           .dither_stipple = (t > 0.62F),
                                                           .dither_level = 9U,
                                                       });
        if (t < 0.75F) {
            const wope::f32 cs = s * 0.82F;
            const wope::Mat4 core_m =
                wope::mat4_translation(wpos + wope::Vec3{0.0F, 0.34F * s, 0.0F}) *
                wope::mat4_rotation_y(-t * 6.5F) * wope::mat4_scale({cs, cs, cs});
            rasterizer_.draw_mesh(assets_.explosion_core, wope::DrawParams3D{
                                                              .model = core_m,
                                                              .tint = kColWhite,
                                                              .unlit = true,
                                                          });
        }
    }

    // 8. 3D Presentation Particles (tumbling brick debris, sparks, smoke cubes).
    particles_.render(rasterizer_);

    // 9. 3D Forest Trees (trunks + elevated canopies; dither peek-through when a tank is underneath).
    auto forest_view =
        registry.view<const ForestTileComponent, const wope::components::TransformComponent>();
    for (auto entity : forest_view) {
        const auto& tf = forest_view.get<const wope::components::TransformComponent>(entity);
        const wope::Vec3 wpos = sim_to_world_pos(tf.position.x + 4.0F, tf.position.y + 4.0F, 0.0F);
        rasterizer_.draw_contact_shadow(wpos, 0.96F, 0.96F, kColBlack);

        const wope::Mat4 tm = wope::mat4_translation(wpos);
        rasterizer_.draw_mesh(assets_.tree_trunk, wope::DrawParams3D{.model = tm});

        bool tank_underneath = false;
        for (const auto& tp : tank_world_positions_) {
            if (std::abs(tp.x - wpos.x) < 1.35F && std::abs(tp.z - wpos.z) < 1.35F) {
                tank_underneath = true;
                break;
            }
        }
        rasterizer_.draw_mesh(assets_.tree_canopy, wope::DrawParams3D{
                                                       .model = tm,
                                                       .texture = assets_.forest_tex.view(),
                                                       .dither_stipple = tank_underneath,
                                                       .dither_level = 10U,
                                                   });
    }

    // 10. 3D Energy Shield Domes (rotating cutout Bayer-stippled barrier around shielded tanks).
    auto shield_view =
        registry.view<const ShieldRingComponent, const wope::components::TransformComponent>();
    for (auto entity : shield_view) {
        const auto& ring = shield_view.get<const ShieldRingComponent>(entity);
        const auto& tf = shield_view.get<const wope::components::TransformComponent>(entity);
        const wope::Vec3 wpos = sim_to_world_pos(tf.position.x + 8.0F, tf.position.y + 8.0F, 0.0F);
        const wope::Mat4 sm =
            wope::mat4_translation(wpos) * wope::mat4_rotation_y(anim_time_ * 4.0F);
        const wope::Color scol = (ring.frame == 0U) ? kColCyan : kColWhite;
        rasterizer_.draw_mesh(assets_.shield_dome, wope::DrawParams3D{
                                                       .model = sm,
                                                       .tint = scol,
                                                       .unlit = true,
                                                       .double_sided = true,
                                                       .dither_stipple = true,
                                                       .dither_level = 7U,
                                                       .dither_phase = static_cast<wope::u8>(ring.frame * 2U),
                                                       .write_depth = false,
                                                   });
    }
}

}  // namespace tank_u_3d
