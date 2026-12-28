#include "tu3d_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <vector>
#include <entt/entity/registry.hpp>

#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"

namespace tank_u_3d {

namespace {

inline constexpr wope::usize kMaxParticles3D = 420U;
inline constexpr wope::usize kMaxDestructions3D = 48U;
inline constexpr wope::usize kMaxTransientLights3D = 12U;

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

[[nodiscard]] wope::Vec2 event_hit_dir(const SimEvent& ev) noexcept {
    if (ev.hit_dir.x * ev.hit_dir.x + ev.hit_dir.y * ev.hit_dir.y > 1.0e-4F) {
        return ev.hit_dir;
    }
    return direction_to_vec(ev.dir);
}

[[nodiscard]] wope::Color tank_rim_color(const TankComponent& tank) noexcept {
    if (tank.is_player) {
        return player_accent_color(tank.player_index);
    }
    switch (tank.kind) {
        case TankKind::Fast:
            return kColCyan;
        case TankKind::Power:
            return kColOrange;
        case TankKind::Armor:
            return kColGoldLight;
        default:
            return kColSilver;
    }
}

}  // namespace

void TankU3DRenderer::initialize(wope::u32 viewport_width, wope::u32 viewport_height) {
    rasterizer_.resize(viewport_width, viewport_height);
    assets_.build();
    terrain_built_ = false;
    stage_cached_ = false;
    cached_map_revision_ = 0U;
    cached_stage_index_ = 0U;
    particles_.set_capacity(kMaxParticles3D);
    shockwaves_.set_capacity(36U);
    decals_.set_capacity(128U);
    spark_streaks_.set_capacity(112U);
    clear_fx();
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
    shockwaves_.clear();
    decals_.clear();
    spark_streaks_.clear();
    destructions_.clear();
    transient_lights_.clear();
    tank_anims_.clear();
    giant_hit_spring_.reset(0.0F);
    giant_death_anim_.reset();
    giant_stack_smoke_acc_ = 0.0F;
    pursuit_danger_01_ = 0.0F;
    flash_strength_ = 0.0F;
    camera_rig_.clear_trauma();
}

void TankU3DRenderer::spawn_transient_light(wope::Vec3 pos, wope::Color color, wope::f32 radius,
                                            wope::f32 intensity, wope::f32 duration) {
    if (transient_lights_.size() >= kMaxTransientLights3D) {
        transient_lights_.erase(transient_lights_.begin());
    }
    transient_lights_.push_back(TransientLight3D{
        .pos = pos,
        .color = color,
        .radius = radius,
        .intensity = intensity,
        .life = 0.0F,
        .max_life = std::max(0.04F, duration),
    });
}

TankU3DRenderer::TankAnimState3D& TankU3DRenderer::find_or_create_tank_anim(
    wope::u32 sim_id, Direction facing, wope::Vec2 sim_pos) {
    for (auto& entry : tank_anims_) {
        if (entry.sim_id == sim_id) {
            return entry;
        }
    }
    tank_anims_.push_back(TankAnimState3D{
        .sim_id = sim_id,
        .last_facing = facing,
        .last_sim_pos = sim_pos,
        .seen_this_frame = true,
    });
    return tank_anims_.back();
}

const TankU3DRenderer::TankAnimState3D* TankU3DRenderer::find_tank_anim(
    wope::u32 sim_id) const noexcept {
    for (const auto& entry : tank_anims_) {
        if (entry.sim_id == sim_id) {
            return &entry;
        }
    }
    return nullptr;
}

void TankU3DRenderer::consume_sim_events(std::span<const SimEvent> events) {
    const auto push_destruction = [&](bool is_brick, PropKind kind, wope::Vec3 pos,
                                      wope::Vec2 hit_dir, wope::f32 collapse_dur,
                                      wope::f32 smoke_dur, wope::f32 smoke_interval) {
        if (destructions_.size() >= kMaxDestructions3D) {
            destructions_.erase(destructions_.begin());
        }
        ActiveDestruction3D entry{};
        entry.is_brick = is_brick;
        entry.prop_kind = kind;
        entry.world_pos = pos;
        entry.anim.collapse_duration = collapse_dur;
        entry.anim.smoke_interval = smoke_interval;
        entry.anim.trigger(hit_dir.x, hit_dir.y, smoke_dur);
        destructions_.push_back(entry);
    };

    for (const auto& ev : events) {
        const wope::Vec3 wpos = sim_to_world_pos(ev.sim_pos.x, ev.sim_pos.y, 0.55F);
        const wope::Vec3 gpos{wpos.x, 0.0F, wpos.z};
        const wope::Vec2 hdir = event_hit_dir(ev);
        const wope::Vec3 impact3{hdir.x, 0.35F, hdir.y};

        switch (ev.kind) {
            case SimEventKind::TankFired: {
                // Spring pitch-back kick + muzzle flash + barrel smoke puff + transient light.
                if (ev.tank_sim_id != 0U) {
                    auto& ta = find_or_create_tank_anim(ev.tank_sim_id, ev.dir, ev.sim_pos);
                    ta.pitch_spring.impulse(2.4F);
                    ta.muzzle_flash_timer = 0.075F;
                }
                particles_.emit_sparks(wope::fx::SparkBurstParams3D{
                    .origin = {wpos.x, 0.72F, wpos.z},
                    .bias_dir = {hdir.x * 0.9F, 0.25F, hdir.y * 0.9F},
                    .start_color = kColGoldLight,
                    .end_color = kColOrange,
                    .count = 5U,
                    .min_speed = 3.2F,
                    .max_speed = 6.2F,
                    .size = 0.12F,
                    .end_size = 0.04F,
                    .min_life = 0.12F,
                    .max_life = 0.24F,
                });
                particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                    .origin = {wpos.x, 0.74F, wpos.z},
                    .start_color = {184U, 180U, 174U, 255U},
                    .end_color = {112U, 114U, 120U, 255U},
                    .count = 2U,
                    .rise_speed = 1.4F,
                    .horizontal_speed = 0.85F,
                    .start_size = 0.16F,
                    .end_size = 0.42F,
                    .min_life = 0.35F,
                    .max_life = 0.65F,
                    .spread_xz = 0.12F,
                });
                spawn_transient_light({wpos.x, 0.95F, wpos.z}, kColGoldLight, 5.0F, 0.95F, 0.08F);
                break;
            }
            case SimEventKind::BrickDestroyed: {
                push_destruction(true, PropKind::SupplyCrate, gpos, hdir, 0.36F, 2.1F, 0.24F);
                particles_.emit_destruction_burst(wope::fx::DestructionBurstParams3D{
                    .origin = wpos,
                    .impact_dir = impact3,
                    .debris_color_a = {198U, 82U, 42U, 255U},
                    .debris_color_b = {138U, 52U, 24U, 255U},
                    .smoke_start_color = {152U, 116U, 96U, 255U},
                    .smoke_end_color = {92U, 88U, 86U, 255U},
                    .flash_color = kColOrange,
                    .debris_count = 9U,
                    .smoke_count = 4U,
                    .spark_count = 4U,
                    .scale = 0.85F,
                });
                decals_.emit(wope::fx::Decal3D{
                    .center = {wpos.x, 0.025F, wpos.z},
                    .half_extents = {0.58F, 0.58F},
                    .yaw_rad = std::atan2(hdir.x, hdir.y),
                    .color = {88U, 48U, 32U, 255U},
                    .max_life = 10.0F,
                    .base_dither_level = 10U,
                    .shape = wope::fx::DecalShape3D::Quad,
                });
                camera_rig_.add_trauma(0.14F);
                break;
            }
            case SimEventKind::SteelHit: {
                spark_streaks_.emit_burst(wpos, {-hdir.x, 0.6F, -hdir.y}, 7U, 9.5F, kColCyan,
                                          0.22F);
                particles_.emit_sparks(wope::fx::SparkBurstParams3D{
                    .origin = wpos,
                    .bias_dir = {-hdir.x * 0.6F, 0.5F, -hdir.y * 0.6F},
                    .start_color = kColWhite,
                    .end_color = kColCyan,
                    .count = 6U,
                    .min_speed = 4.5F,
                    .max_speed = 9.0F,
                });
                spawn_transient_light(wpos, kColCyan, 4.2F, 0.75F, 0.09F);
                break;
            }
            case SimEventKind::SteelDestroyed: {
                particles_.emit_destruction_burst(wope::fx::DestructionBurstParams3D{
                    .origin = wpos,
                    .impact_dir = impact3,
                    .debris_color_a = kColSilver,
                    .debris_color_b = kColSilverDark,
                    .smoke_start_color = {180U, 206U, 236U, 255U},
                    .smoke_end_color = {86U, 92U, 104U, 255U},
                    .flash_color = kColCyan,
                    .debris_count = 12U,
                    .smoke_count = 5U,
                    .spark_count = 10U,
                    .scale = 1.0F,
                });
                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = {wpos.x, 0.05F, wpos.z},
                    .color = kColCyan,
                    .end_color = kColSilver,
                    .start_radius = 0.25F,
                    .end_radius = 2.0F,
                    .max_life = 0.32F,
                });
                spark_streaks_.emit_burst(wpos, {0.0F, 0.8F, 0.0F}, 12U, 11.0F, kColCyan, 0.28F);
                decals_.emit(wope::fx::Decal3D{
                    .center = {wpos.x, 0.025F, wpos.z},
                    .half_extents = {0.66F, 0.66F},
                    .color = {32U, 36U, 46U, 255U},
                    .max_life = 12.0F,
                    .base_dither_level = 12U,
                    .shape = wope::fx::DecalShape3D::Disc,
                });
                camera_rig_.add_trauma(0.28F);
                break;
            }
            case SimEventKind::PropHit: {
                const auto pkind = static_cast<PropKind>(
                    std::min<wope::u32>(ev.value, static_cast<wope::u32>(PropKind::Count) - 1U));
                const wope::Color c0 = (pkind == PropKind::SandbagBarricade)
                                           ? wope::Color{198U, 178U, 134U, 255U}
                                           : wope::Color{188U, 144U, 88U, 255U};
                particles_.emit_burst(wope::fx::ParticleBurstParams3D{
                    .origin = wpos,
                    .color_a = c0,
                    .color_b = {112U, 96U, 72U, 255U},
                    .count = 6U,
                    .speed = 3.8F,
                    .size = 0.18F,
                });
                spark_streaks_.emit_burst(wpos, {-hdir.x, 0.5F, -hdir.y}, 4U, 7.0F, kColGoldLight,
                                          0.18F);
                break;
            }
            case SimEventKind::PropDestroyed: {
                const auto pkind = static_cast<PropKind>(
                    std::min<wope::u32>(ev.value, static_cast<wope::u32>(PropKind::Count) - 1U));
                wope::f32 collapse_dur = 0.42F;
                wope::f32 smoke_dur = 3.0F;
                wope::f32 smoke_interval = 0.17F;
                wope::Color deb_a{176U, 132U, 78U, 255U};
                wope::Color deb_b{112U, 76U, 42U, 255U};
                wope::Color smk_a{160U, 148U, 132U, 255U};
                wope::Color smk_b{88U, 88U, 94U, 255U};
                wope::f32 scale = 1.0F;

                if (pkind == PropKind::ExplosiveBarrel) {
                    collapse_dur = 0.30F;
                    smoke_dur = 4.6F;
                    smoke_interval = 0.14F;
                    deb_a = kColRed;
                    deb_b = {62U, 64U, 74U, 255U};
                    smk_a = {244U, 128U, 38U, 255U};
                    smk_b = {44U, 44U, 50U, 255U};
                    scale = 1.25F;
                } else if (pkind == PropKind::SandbagBarricade) {
                    collapse_dur = 0.36F;
                    smoke_dur = 2.8F;
                    smoke_interval = 0.18F;
                    deb_a = {196U, 174U, 128U, 255U};
                    deb_b = {144U, 122U, 84U, 255U};
                    smk_a = {206U, 188U, 152U, 255U};
                    smk_b = {138U, 128U, 114U, 255U};
                    scale = 0.95F;
                } else if (pkind == PropKind::WatchTower) {
                    collapse_dur = 0.72F;
                    smoke_dur = 5.0F;
                    smoke_interval = 0.13F;
                    deb_a = {146U, 102U, 58U, 255U};
                    deb_b = {96U, 104U, 118U, 255U};
                    smk_a = {112U, 96U, 88U, 255U};
                    smk_b = {46U, 46U, 54U, 255U};
                    scale = 1.45F;
                }

                push_destruction(false, pkind, gpos, hdir, collapse_dur, smoke_dur, smoke_interval);
                particles_.emit_destruction_burst(wope::fx::DestructionBurstParams3D{
                    .origin = {wpos.x, pkind == PropKind::WatchTower ? 1.15F : 0.55F, wpos.z},
                    .impact_dir = impact3,
                    .debris_color_a = deb_a,
                    .debris_color_b = deb_b,
                    .smoke_start_color = smk_a,
                    .smoke_end_color = smk_b,
                    .flash_color = kColGoldLight,
                    .debris_count = (pkind == PropKind::WatchTower) ? 16U : 11U,
                    .smoke_count = (pkind == PropKind::WatchTower) ? 9U : 6U,
                    .spark_count = (pkind == PropKind::ExplosiveBarrel) ? 14U : 6U,
                    .scale = scale,
                });
                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = {wpos.x, 0.05F, wpos.z},
                    .color = (pkind == PropKind::SandbagBarricade) ? deb_a : kColOrange,
                    .end_color = smk_b,
                    .start_radius = 0.30F,
                    .end_radius = (pkind == PropKind::WatchTower) ? 2.8F : 1.9F,
                    .max_life = 0.40F,
                });
                decals_.emit(wope::fx::Decal3D{
                    .center = {wpos.x, 0.025F, wpos.z},
                    .half_extents = {0.72F * scale, 0.72F * scale},
                    .yaw_rad = std::atan2(hdir.x, hdir.y),
                    .color = (pkind == PropKind::SandbagBarricade)
                                 ? wope::Color{116U, 102U, 74U, 255U}
                                 : wope::Color{34U, 30U, 30U, 255U},
                    .max_life = 14.0F,
                    .base_dither_level = 12U,
                    .shape = wope::fx::DecalShape3D::Disc,
                });
                spark_streaks_.emit_burst(wpos, impact3, 8U, 9.5F, kColGoldLight, 0.26F);
                camera_rig_.add_trauma((pkind == PropKind::WatchTower) ? 0.40F : 0.20F);
                break;
            }
            case SimEventKind::BarrelExplosion: {
                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = {wpos.x, 0.06F, wpos.z},
                    .color = kColGoldLight,
                    .end_color = kColRed,
                    .start_radius = 0.45F,
                    .end_radius = 4.6F,
                    .max_life = 0.46F,
                    .emissive = 1.0F,
                });
                decals_.emit(wope::fx::Decal3D{
                    .center = {wpos.x, 0.03F, wpos.z},
                    .half_extents = {1.55F, 1.55F},
                    .color = {20U, 18U, 22U, 255U},
                    .max_life = 18.0F,
                    .base_dither_level = 14U,
                    .shape = wope::fx::DecalShape3D::Disc,
                });
                spark_streaks_.emit_burst({wpos.x, 0.70F, wpos.z}, {0.0F, 0.85F, 0.0F}, 20U,
                                          13.5F, kColGoldLight, 0.34F);
                particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                    .origin = {wpos.x, 0.65F, wpos.z},
                    .start_color = {238U, 114U, 34U, 255U},
                    .end_color = {46U, 46U, 54U, 255U},
                    .count = 10U,
                    .rise_speed = 3.2F,
                    .horizontal_speed = 1.4F,
                    .start_size = 0.42F,
                    .end_size = 1.25F,
                    .min_life = 1.10F,
                    .max_life = 1.95F,
                    .spread_xz = 0.65F,
                    .buoyancy = 1.6F,
                });
                spawn_transient_light({wpos.x, 1.35F, wpos.z}, kColOrange, 11.0F, 1.85F, 0.34F);
                flash_color_ = {255U, 196U, 118U, 255U};
                flash_strength_ = std::max(flash_strength_, 0.28F);
                camera_rig_.add_trauma(0.58F);
                break;
            }
            case SimEventKind::TankHit: {
                if (ev.tank_sim_id != 0U) {
                    auto& ta = find_or_create_tank_anim(ev.tank_sim_id, ev.dir, ev.sim_pos);
                    ta.roll_spring.impulse(3.8F);
                    ta.pitch_spring.impulse(-2.2F);
                    ta.hit_flash_timer = 0.12F;
                }
                spark_streaks_.emit_burst(wpos, {0.0F, 0.7F, 0.0F}, 9U, 9.5F, kColOrange, 0.24F);
                particles_.emit_sparks(wope::fx::SparkBurstParams3D{
                    .origin = wpos,
                    .count = 8U,
                });
                spawn_transient_light(wpos, kColOrange, 5.5F, 1.1F, 0.14F);
                camera_rig_.add_trauma(0.18F);
                break;
            }
            case SimEventKind::TankDestroyed: {
                particles_.emit_destruction_burst(wope::fx::DestructionBurstParams3D{
                    .origin = wpos,
                    .impact_dir = {0.0F, 0.6F, 0.0F},
                    .debris_color_a = kColOrange,
                    .debris_color_b = {68U, 66U, 74U, 255U},
                    .smoke_start_color = {224U, 108U, 34U, 255U},
                    .smoke_end_color = {54U, 54U, 62U, 255U},
                    .flash_color = kColGoldLight,
                    .debris_count = 14U,
                    .smoke_count = 9U,
                    .spark_count = 14U,
                    .scale = 1.25F,
                });
                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = {wpos.x, 0.06F, wpos.z},
                    .color = kColOrange,
                    .end_color = kColRed,
                    .start_radius = 0.35F,
                    .end_radius = 3.2F,
                    .max_life = 0.42F,
                });
                decals_.emit(wope::fx::Decal3D{
                    .center = {wpos.x, 0.025F, wpos.z},
                    .half_extents = {1.10F, 1.10F},
                    .color = {22U, 20U, 24U, 255U},
                    .max_life = 16.0F,
                    .base_dither_level = 13U,
                    .shape = wope::fx::DecalShape3D::Disc,
                });
                spark_streaks_.emit_burst(wpos, {0.0F, 0.85F, 0.0F}, 14U, 11.5F, kColGoldLight,
                                          0.32F);
                spawn_transient_light({wpos.x, 1.2F, wpos.z}, kColOrange, 9.0F, 1.6F, 0.26F);
                if (ev.is_player) {
                    flash_color_ = {240U, 64U, 48U, 255U};
                    flash_strength_ = std::max(flash_strength_, 0.40F);
                }
                camera_rig_.add_trauma(ev.is_player ? 0.65F : 0.42F);
                break;
            }
            case SimEventKind::EagleDestroyed: {
                particles_.emit_destruction_burst(wope::fx::DestructionBurstParams3D{
                    .origin = wpos,
                    .debris_color_a = kColGold,
                    .debris_color_b = kColRed,
                    .debris_count = 24U,
                    .smoke_count = 14U,
                    .spark_count = 20U,
                    .scale = 1.6F,
                });
                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = {wpos.x, 0.06F, wpos.z},
                    .color = kColGoldLight,
                    .end_color = kColRed,
                    .start_radius = 0.5F,
                    .end_radius = 5.5F,
                    .max_life = 0.55F,
                });
                decals_.emit(wope::fx::Decal3D{
                    .center = {wpos.x, 0.03F, wpos.z},
                    .half_extents = {1.6F, 1.6F},
                    .color = {18U, 16U, 20U, 255U},
                    .max_life = 20.0F,
                    .base_dither_level = 14U,
                    .shape = wope::fx::DecalShape3D::Disc,
                });
                spawn_transient_light({wpos.x, 1.5F, wpos.z}, kColGoldLight, 12.0F, 2.0F, 0.45F);
                flash_color_ = {255U, 96U, 48U, 255U};
                flash_strength_ = std::max(flash_strength_, 0.52F);
                camera_rig_.add_trauma(1.0F);
                break;
            }
            case SimEventKind::PowerUpCollected: {
                particles_.emit_sparks(wope::fx::SparkBurstParams3D{
                    .origin = wpos,
                    .bias_dir = {0.0F, 0.9F, 0.0F},
                    .start_color = kColGoldLight,
                    .end_color = kColCyan,
                    .count = 12U,
                    .min_speed = 3.5F,
                    .max_speed = 7.0F,
                });
                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = {wpos.x, 0.05F, wpos.z},
                    .color = kColGoldLight,
                    .end_color = kColCyan,
                    .start_radius = 0.30F,
                    .end_radius = 2.1F,
                    .max_life = 0.35F,
                });
                spawn_transient_light({wpos.x, 1.0F, wpos.z}, kColCyan, 6.0F, 1.1F, 0.22F);
                break;
            }
            case SimEventKind::GiantFootstep: {
                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = {wpos.x, 0.05F, wpos.z},
                    .color = {186U, 166U, 148U, 255U},
                    .end_color = {96U, 88U, 86U, 255U},
                    .start_radius = 0.25F,
                    .end_radius = 1.75F,
                    .max_life = 0.34F,
                    .emissive = 0.25F,
                });
                decals_.emit(wope::fx::Decal3D{
                    .center = {wpos.x, 0.025F, wpos.z},
                    .half_extents = {0.42F, 0.52F},
                    .yaw_rad = std::atan2(-hdir.x, -hdir.y),
                    .color = {28U, 24U, 28U, 255U},
                    .max_life = 10.0F,
                    .base_dither_level = 11U,
                    .shape = wope::fx::DecalShape3D::Disc,
                });
                particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                    .origin = {wpos.x, 0.14F, wpos.z},
                    .start_color = {152U, 138U, 126U, 255U},
                    .end_color = {92U, 88U, 94U, 255U},
                    .count = 3U,
                    .rise_speed = 1.6F,
                    .horizontal_speed = 1.15F,
                    .start_size = 0.22F,
                    .end_size = 0.62F,
                    .min_life = 0.45F,
                    .max_life = 0.85F,
                    .spread_xz = 0.30F,
                });
                wope::f32 foot_trauma = 0.12F;
                if (has_local_player_world_) {
                    const wope::f32 d = wope::distance(gpos, local_player_world_pos_);
                    const wope::f32 prox = std::clamp(1.0F - d / 16.0F, 0.0F, 1.0F);
                    foot_trauma = 0.06F + 0.24F * prox * prox;
                }
                camera_rig_.add_trauma(foot_trauma);
                break;
            }
            case SimEventKind::GiantHit: {
                const wope::f32 dmg_f = static_cast<wope::f32>(std::max(1U, ev.value));
                giant_hit_spring_.impulse(-2.8F - 1.1F * dmg_f);
                spark_streaks_.emit_burst({wpos.x, 1.35F, wpos.z},
                                          {-hdir.x, 0.55F, -hdir.y}, 10U, 11.5F, kColGoldLight,
                                          0.26F);
                particles_.emit_sparks(wope::fx::SparkBurstParams3D{
                    .origin = {wpos.x, 1.35F, wpos.z},
                    .bias_dir = {-hdir.x * 0.5F, 0.6F, -hdir.y * 0.5F},
                    .start_color = kColGoldLight,
                    .end_color = kColRed,
                    .count = 10U,
                });
                spawn_transient_light({wpos.x, 1.55F, wpos.z}, kColOrange, 7.5F, 1.4F, 0.16F);
                camera_rig_.add_trauma(ev.value >= 3U ? 0.42F : 0.20F);
                break;
            }
            case SimEventKind::GiantStomp: {
                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = {wpos.x, 0.06F, wpos.z},
                    .color = kColRed,
                    .end_color = kColOrange,
                    .start_radius = 0.45F,
                    .end_radius = 4.0F,
                    .max_life = 0.46F,
                    .emissive = 0.95F,
                });
                decals_.emit(wope::fx::Decal3D{
                    .center = {wpos.x, 0.03F, wpos.z},
                    .half_extents = {1.35F, 1.35F},
                    .color = {24U, 16U, 18U, 255U},
                    .max_life = 15.0F,
                    .base_dither_level = 13U,
                    .shape = wope::fx::DecalShape3D::Disc,
                });
                spark_streaks_.emit_burst({wpos.x, 0.65F, wpos.z}, {0.0F, 0.85F, 0.0F}, 18U,
                                          12.5F, kColRed, 0.34F);
                particles_.emit_destruction_burst(wope::fx::DestructionBurstParams3D{
                    .origin = {wpos.x, 0.55F, wpos.z},
                    .debris_color_a = {144U, 128U, 118U, 255U},
                    .debris_color_b = {78U, 66U, 62U, 255U},
                    .smoke_start_color = {220U, 64U, 42U, 255U},
                    .smoke_end_color = {58U, 52U, 58U, 255U},
                    .debris_count = 14U,
                    .smoke_count = 8U,
                    .spark_count = 12U,
                    .scale = 1.35F,
                });
                spawn_transient_light({wpos.x, 1.3F, wpos.z}, kColRed, 10.5F, 1.8F, 0.30F);
                flash_color_ = {232U, 36U, 38U, 255U};
                flash_strength_ = std::max(flash_strength_, 0.46F);
                camera_rig_.add_trauma(0.80F);
                break;
            }
            case SimEventKind::GiantDestroyed: {
                giant_death_anim_.collapse_duration = 1.25F;
                giant_death_anim_.smoke_interval = 0.11F;
                giant_death_anim_.trigger(hdir.x, hdir.y, 6.0F);
                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = {wpos.x, 0.07F, wpos.z},
                    .color = kColGoldLight,
                    .end_color = kColRed,
                    .start_radius = 0.60F,
                    .end_radius = 6.5F,
                    .max_life = 0.65F,
                    .emissive = 1.0F,
                });
                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = {wpos.x, 0.09F, wpos.z},
                    .color = kColOrange,
                    .end_color = {88U, 34U, 28U, 255U},
                    .start_radius = 0.35F,
                    .end_radius = 4.4F,
                    .max_life = 0.50F,
                    .emissive = 0.9F,
                });
                decals_.emit(wope::fx::Decal3D{
                    .center = {wpos.x, 0.03F, wpos.z},
                    .half_extents = {2.1F, 2.1F},
                    .color = {18U, 16U, 20U, 255U},
                    .max_life = 25.0F,
                    .base_dither_level = 15U,
                    .shape = wope::fx::DecalShape3D::Disc,
                });
                particles_.emit_destruction_burst(wope::fx::DestructionBurstParams3D{
                    .origin = {wpos.x, 1.35F, wpos.z},
                    .debris_color_a = kColRed,
                    .debris_color_b = {68U, 72U, 86U, 255U},
                    .smoke_start_color = {252U, 146U, 42U, 255U},
                    .smoke_end_color = {40U, 40U, 48U, 255U},
                    .flash_color = kColGoldLight,
                    .debris_count = 26U,
                    .smoke_count = 16U,
                    .spark_count = 24U,
                    .scale = 1.8F,
                });
                spark_streaks_.emit_burst({wpos.x, 1.4F, wpos.z}, {0.0F, 0.95F, 0.0F}, 26U,
                                          14.0F, kColGoldLight, 0.42F);
                spawn_transient_light({wpos.x, 2.0F, wpos.z}, kColGoldLight, 14.0F, 2.2F, 0.55F);
                flash_color_ = {255U, 214U, 142U, 255U};
                flash_strength_ = std::max(flash_strength_, 0.48F);
                camera_rig_.add_trauma(1.0F);
                break;
            }
            case SimEventKind::StageStart: {
                clear_fx();
                break;
            }
            default:
                break;
        }
    }
}

void TankU3DRenderer::update(wope::f32 dt, const entt::registry& registry,
                             const TankU3DStateComponent& state) {
    if (stage_cached_ && cached_stage_index_ != state.stage_index) {
        clear_fx();
    }
    cached_stage_index_ = state.stage_index;
    stage_cached_ = true;

    if (state.phase == GamePhase::Paused) {
        return;
    }

    const wope::f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
    anim_time_ += safe_dt;

    // Track local player position for camera follow & Giant proximity danger/shake.
    wope::Vec3 follow_world{};
    const wope::Vec3* follow_ptr = nullptr;
    has_local_player_world_ = false;
    const entt::entity local_e = state.player_entities[state.local_player_index % kMaxPlayers];
    if (local_e != entt::null && registry.valid(local_e) &&
        registry.all_of<wope::components::TransformComponent>(local_e)) {
        const auto& tf = registry.get<wope::components::TransformComponent>(local_e);
        follow_world = sim_to_world_pos(tf.position.x + 8.0F, tf.position.y + 8.0F);
        follow_ptr = &follow_world;
        local_player_world_pos_ = follow_world;
        has_local_player_world_ = true;
    }

    camera_rig_.update(safe_dt, follow_ptr);
    particles_.update(safe_dt);
    shockwaves_.update(safe_dt);
    decals_.update(safe_dt);
    spark_streaks_.update(safe_dt);

    // Decay screen flash.
    if (flash_strength_ > 0.0F) {
        flash_strength_ = std::max(0.0F, flash_strength_ - safe_dt * 1.85F);
    }

    // Update transient point lights.
    for (auto it = transient_lights_.begin(); it != transient_lights_.end();) {
        it->life += safe_dt;
        if (it->life >= it->max_life) {
            it = transient_lights_.erase(it);
        } else {
            ++it;
        }
    }

    // Advance per-prop / per-brick multi-stage destruction animations & lingering smoke plumes!
    for (auto it = destructions_.begin(); it != destructions_.end();) {
        const bool emit_smoke = it->anim.update(safe_dt);
        if (emit_smoke) {
            wope::Color sc0{104U, 98U, 94U, 255U};
            wope::Color sc1{172U, 174U, 180U, 255U};
            wope::f32 rise = 2.1F;
            wope::f32 start_s = 0.24F;
            wope::f32 end_s = 0.78F;
            if (!it->is_brick && it->prop_kind == PropKind::ExplosiveBarrel) {
                sc0 = {52U, 46U, 46U, 255U};
                sc1 = {112U, 114U, 122U, 255U};
                rise = 2.6F;
                start_s = 0.30F;
                end_s = 0.96F;
            } else if (!it->is_brick && it->prop_kind == PropKind::WatchTower) {
                sc0 = {58U, 54U, 56U, 255U};
                sc1 = {132U, 134U, 142U, 255U};
                rise = 2.8F;
                start_s = 0.32F;
                end_s = 1.05F;
            } else if (!it->is_brick && it->prop_kind == PropKind::SandbagBarricade) {
                sc0 = {184U, 168U, 138U, 255U};
                sc1 = {138U, 132U, 122U, 255U};
                rise = 1.5F;
            }
            particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                .origin = {it->world_pos.x, 0.26F, it->world_pos.z},
                .start_color = sc0,
                .end_color = sc1,
                .count = 2U,
                .rise_speed = rise,
                .horizontal_speed = 0.55F,
                .start_size = start_s,
                .end_size = end_s,
                .min_life = 0.75F,
                .max_life = 1.35F,
                .spread_xz = 0.28F,
                .buoyancy = 1.15F,
            });
        }
        if (!it->anim.active) {
            it = destructions_.erase(it);
        } else {
            ++it;
        }
    }

    // Update per-tank springs (firing pitch recoil, turning lean, exhaust smoke, damage smoke).
    for (auto& ta : tank_anims_) {
        ta.seen_this_frame = false;
    }
    auto tank_view = registry.view<const TankComponent, const wope::components::TransformComponent>();
    for (auto entity : tank_view) {
        const auto& tank = tank_view.get<const TankComponent>(entity);
        if (!tank.alive) {
            continue;
        }
        const auto& tf = tank_view.get<const wope::components::TransformComponent>(entity);
        const wope::Vec2 cur_pos{tf.position.x, tf.position.y};
        auto& ta = find_or_create_tank_anim(tank.sim_id, tank.facing, cur_pos);
        ta.seen_this_frame = true;

        if (tank.facing != ta.last_facing) {
            // Subtle lateral turn lean impulse when changing heading.
            const wope::f32 sign = (static_cast<int>(tank.facing) > static_cast<int>(ta.last_facing))
                                       ? 1.0F
                                       : -1.0F;
            ta.roll_spring.impulse(sign * 1.45F);
            ta.last_facing = tank.facing;
        }

        const wope::f32 moved_sq = (cur_pos.x - ta.last_sim_pos.x) * (cur_pos.x - ta.last_sim_pos.x) +
                                   (cur_pos.y - ta.last_sim_pos.y) * (cur_pos.y - ta.last_sim_pos.y);
        ta.last_sim_pos = cur_pos;
        const bool is_moving = moved_sq > 0.01F;

        (void)ta.pitch_spring.step(is_moving ? -0.035F : 0.0F, 95.0F, 12.0F, safe_dt);
        (void)ta.roll_spring.step(0.0F, 85.0F, 11.0F, safe_dt);
        if (ta.muzzle_flash_timer > 0.0F) {
            ta.muzzle_flash_timer = std::max(0.0F, ta.muzzle_flash_timer - safe_dt);
        }
        if (ta.hit_flash_timer > 0.0F) {
            ta.hit_flash_timer = std::max(0.0F, ta.hit_flash_timer - safe_dt);
        }

        const wope::Vec3 wpos = sim_to_world_pos(cur_pos.x + 8.0F, cur_pos.y + 8.0F, 0.0F);
        // Engine exhaust smoke puffs while driving.
        if (is_moving) {
            ta.exhaust_acc += safe_dt;
            if (ta.exhaust_acc >= 0.22F) {
                ta.exhaust_acc -= 0.22F;
                const wope::Vec2 fdir = direction_to_vec(tank.facing);
                const wope::Vec3 rear{wpos.x - fdir.x * 0.72F, 0.48F, wpos.z - fdir.y * 0.72F};
                particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                    .origin = rear,
                    .start_color = {118U, 122U, 130U, 255U},
                    .end_color = {166U, 170U, 178U, 255U},
                    .count = 1U,
                    .rise_speed = 1.15F,
                    .horizontal_speed = 0.45F,
                    .start_size = 0.13F,
                    .end_size = 0.34F,
                    .min_life = 0.32F,
                    .max_life = 0.52F,
                    .spread_xz = 0.08F,
                    .buoyancy = 0.9F,
                });
            }
        }
        // Burning/damaged tank smoke + sparks when HP < max HP (e.g. damaged Armor tanks).
        if (tank.hp < tank.max_hp) {
            ta.damage_smoke_acc += safe_dt;
            if (ta.damage_smoke_acc >= 0.14F) {
                ta.damage_smoke_acc -= 0.14F;
                particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                    .origin = {wpos.x, 0.85F, wpos.z},
                    .start_color = {64U, 58U, 58U, 255U},
                    .end_color = {118U, 118U, 124U, 255U},
                    .count = 2U,
                    .rise_speed = 2.0F,
                    .horizontal_speed = 0.55F,
                    .start_size = 0.20F,
                    .end_size = 0.58F,
                    .min_life = 0.55F,
                    .max_life = 0.95F,
                    .spread_xz = 0.18F,
                });
                particles_.emit_sparks(wope::fx::SparkBurstParams3D{
                    .origin = {wpos.x, 0.82F, wpos.z},
                    .count = 2U,
                    .min_speed = 2.4F,
                    .max_speed = 4.6F,
                    .size = 0.10F,
                    .min_life = 0.14F,
                    .max_life = 0.28F,
                });
            }
        }
    }
    tank_anims_.erase(std::remove_if(tank_anims_.begin(), tank_anims_.end(),
                                     [](const TankAnimState3D& ta) { return !ta.seen_this_frame; }),
                      tank_anims_.end());

    // Update Giant Enemy hit spring, smokestack exhaust, death collapse smoke, & pursuit danger!
    (void)giant_hit_spring_.step(0.0F, 90.0F, 10.5F, safe_dt);
    wope::f32 target_danger = 0.0F;
    if (state.giant.active && state.giant.alive && !state.giant.dying) {
        if (giant_death_anim_.active || giant_death_anim_.destroyed) {
            giant_death_anim_.reset();
        }
        const wope::Vec3 gworld = sim_to_world_pos(state.giant.sim_pos.x, state.giant.sim_pos.y);
        // Twin dorsal reactor smokestack plumes while charging!
        giant_stack_smoke_acc_ += safe_dt;
        if (giant_stack_smoke_acc_ >= 0.14F) {
            giant_stack_smoke_acc_ -= 0.14F;
            const wope::f32 sy = std::sin(state.giant.yaw_rad);
            const wope::f32 cy = std::cos(state.giant.yaw_rad);
            const wope::Vec3 stack_pos{gworld.x + sy * 0.45F, 2.38F, gworld.z + cy * 0.45F};
            particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                .origin = stack_pos,
                .start_color = {76U, 54U, 58U, 255U},
                .end_color = {124U, 122U, 130U, 255U},
                .count = 2U,
                .rise_speed = 2.4F,
                .horizontal_speed = 0.65F,
                .start_size = 0.22F,
                .end_size = 0.68F,
                .min_life = 0.55F,
                .max_life = 1.05F,
                .spread_xz = 0.26F,
            });
        }
        // Compute proximity danger in [0, 1] relative to local player (or nearest alive player).
        wope::f32 min_world_dist = 100.0F;
        if (has_local_player_world_) {
            min_world_dist = wope::distance(gworld, local_player_world_pos_);
        } else {
            for (auto entity : tank_view) {
                const auto& tank = tank_view.get<const TankComponent>(entity);
                if (!tank.alive || !tank.is_player) {
                    continue;
                }
                const auto& tf = tank_view.get<const wope::components::TransformComponent>(entity);
                const wope::Vec3 pw = sim_to_world_pos(tf.position.x + 8.0F, tf.position.y + 8.0F);
                min_world_dist = std::min(min_world_dist, wope::distance(gworld, pw));
            }
        }
        // Danger ramps smoothly from distance 12.5 tiles down to 3.2 tiles.
        target_danger = std::clamp((12.5F - min_world_dist) / 9.3F, 0.0F, 1.0F);
    } else if (state.giant.active && state.giant.dying) {
        if (!giant_death_anim_.active && !giant_death_anim_.destroyed) {
            giant_death_anim_.collapse_duration = 1.25F;
            giant_death_anim_.smoke_interval = 0.11F;
            giant_death_anim_.trigger(0.0F, 1.0F, 5.5F);
        }
        if (giant_death_anim_.update(safe_dt)) {
            const wope::Vec3 gworld =
                sim_to_world_pos(state.giant.sim_pos.x, state.giant.sim_pos.y);
            particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                .origin = {gworld.x, 0.75F, gworld.z},
                .start_color = {236U, 108U, 34U, 255U},
                .end_color = {42U, 42U, 50U, 255U},
                .count = 4U,
                .rise_speed = 3.1F,
                .horizontal_speed = 1.1F,
                .start_size = 0.42F,
                .end_size = 1.30F,
                .min_life = 0.95F,
                .max_life = 1.85F,
                .spread_xz = 0.85F,
                .buoyancy = 1.5F,
            });
            spark_streaks_.emit_burst({gworld.x, 0.9F, gworld.z}, {0.0F, 0.9F, 0.0F}, 6U, 10.0F,
                                      kColOrange, 0.28F);
        }
    } else {
        giant_death_anim_.reset();
    }

    const wope::f32 blend = std::min(1.0F, safe_dt * 6.0F);
    pursuit_danger_01_ += (target_danger - pursuit_danger_01_) * blend;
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

void TankU3DRenderer::render_destructible_props(const TankU3DStateComponent& state) {
    for (const auto& prop : state.props) {
        if (!prop.alive) {
            continue;
        }
        const wope::usize kind_idx =
            std::min<wope::usize>(static_cast<wope::usize>(prop.kind),
                                  static_cast<wope::usize>(PropKind::Count) - 1U);
        const wope::Vec3 wpos = sim_to_world_pos(prop.sim_pos.x, prop.sim_pos.y, 0.0F);

        const wope::f32 shadow_sz = (prop.kind == PropKind::WatchTower) ? 1.55F : 1.15F;
        rasterizer_.draw_contact_shadow(wpos, shadow_sz, shadow_sz, kColBlack);

        const wope::f32 yaw =
            (prop.kind == PropKind::SandbagBarricade)
                ? 0.0F
                : (static_cast<wope::f32>(prop.sim_id % 4U) * (wope::kPi * 0.5F));
        const bool hit_flash = prop.hit_flash_timer > 0.0F;
        const wope::Color tint =
            hit_flash ? wope::Color{255U, 210U, 180U, 255U} : wope::Color{255U, 255U, 255U, 255U};
        const wope::Color rim_col = (prop.kind == PropKind::ExplosiveBarrel)
                                        ? wope::Color{255U, 198U, 64U, 255U}
                                        : wope::Color{216U, 224U, 240U, 255U};
        rasterizer_.draw_mesh(
            assets_.prop_meshes[kind_idx],
            wope::DrawParams3D{
                .model = wope::mat4_translation(wpos) * wope::mat4_rotation_y(yaw),
                .tint = tint,
                .specular_strength = (prop.kind == PropKind::ExplosiveBarrel) ? 0.38F : 0.16F,
                .shininess = 18.0F,
                .emissive = hit_flash ? 0.45F : 0.0F,
                .rim_strength = (prop.kind == PropKind::ExplosiveBarrel) ? 0.32F : 0.20F,
                .rim_color = rim_col,
            });
    }
}

void TankU3DRenderer::render_active_destructions() {
    for (const auto& entry : destructions_) {
        if (!entry.anim.active || entry.anim.collapse_t >= 1.0F) {
            continue;
        }
        const wope::f32 t = entry.anim.collapse_t;
        const wope::f32 tilt = entry.anim.tilt_angle();
        const wope::f32 squash_y = entry.anim.squash_y();
        const wope::f32 off_y = std::max(0.0F, entry.anim.offset_y());
        const wope::f32 fall_yaw = entry.anim.fall_yaw();

        const wope::Mat4 m =
            wope::mat4_translation({entry.world_pos.x, off_y, entry.world_pos.z}) *
            wope::mat4_rotation_y(fall_yaw) * wope::mat4_rotation_x(tilt) *
            wope::mat4_scale({1.0F + 0.14F * t, squash_y, 1.0F + 0.14F * t});

        const bool fade_out = (t > 0.68F);
        const wope::u8 dither_lvl =
            fade_out ? static_cast<wope::u8>(
                           std::clamp(static_cast<int>((1.0F - (t - 0.68F) / 0.32F) * 14.0F), 2, 14))
                     : 16U;

        const wope::Mesh3D& mesh =
            entry.is_brick
                ? assets_.brick_collapse_mesh
                : assets_.prop_meshes[std::min<wope::usize>(
                      static_cast<wope::usize>(entry.prop_kind),
                      static_cast<wope::usize>(PropKind::Count) - 1U)];
        rasterizer_.draw_mesh(mesh, wope::DrawParams3D{
                                        .model = m,
                                        .tint = {224U, 206U, 198U, 255U},
                                        .dither_stipple = fade_out,
                                        .dither_level = dither_lvl,
                                    });
    }
}

void TankU3DRenderer::render_giant_enemy(const GiantEnemyState& giant) {
    if (!giant.active || (!giant.alive && !giant.dying)) {
        return;
    }

    const wope::Vec3 gpos = sim_to_world_pos(giant.sim_pos.x, giant.sim_pos.y, 0.0F);
    const wope::f32 shadow_scale = giant.dying ? 3.4F : 2.95F;
    rasterizer_.draw_contact_shadow(gpos, shadow_scale, shadow_scale, kColBlack, 10U);

    wope::GaitCycle gait{
        .phase = giant.gait_phase,
        .speed = giant.gait_speed,
        .foot_side = giant.last_foot_side,
    };
    const wope::f32 stride_i = giant.dying ? 0.0F : gait.stride_intensity();

    wope::f32 left_leg = gait.left_leg_angle(0.76F);
    wope::f32 right_leg = gait.right_leg_angle(0.76F);
    // In right-handed coords with local forward -Z, downward limbs (0, -L, 0) swing
    // forward (-Z) for +theta and backward (+Z) for -theta.
    wope::f32 left_knee = -(std::max(0.0F, -left_leg) * 0.90F + 0.14F * stride_i);
    wope::f32 right_knee = -(std::max(0.0F, -right_leg) * 0.90F + 0.14F * stride_i);
    wope::f32 left_arm = gait.left_arm_angle(0.72F);
    wope::f32 right_arm = gait.right_arm_angle(0.72F);
    wope::f32 left_elbow = 0.58F + 0.25F * std::max(0.0F, left_arm);
    wope::f32 right_elbow = 0.58F + 0.25F * std::max(0.0F, right_arm);
    wope::f32 bob_y = giant.dying ? 0.0F : gait.body_bob(0.19F);
    wope::f32 torso_twist = giant.dying ? 0.0F : gait.torso_twist(0.18F);
    wope::f32 forward_lean = giant.dying ? 0.0F : gait.forward_lean(0.24F);

    // Dramatic two-handed overhead raise (+theta forward/up) & ground slam when catching the player!
    if (giant.stomp_anim_timer > 0.0F && !giant.dying) {
        const wope::f32 st = 1.0F - std::clamp(giant.stomp_anim_timer / 0.45F, 0.0F, 1.0F);
        const wope::f32 slam_pitch = (st < 0.35F) ? (2.25F * (st / 0.35F))
                                                  : (2.25F - 2.00F * ((st - 0.35F) / 0.65F));
        left_arm = slam_pitch;
        right_arm = slam_pitch;
        left_elbow = 0.35F;
        right_elbow = 0.35F;
        forward_lean += (st > 0.35F) ? 0.26F : -0.12F;
    }

    // Stagger/hit recoil lean from tank shots & barrel blasts.
    const wope::f32 hit_recoil =
        giant.dying ? 0.0F : std::clamp(giant_hit_spring_.value * 0.22F, -0.40F, 0.40F);
    if (giant.stagger_timer > 0.0F && !giant.dying) {
        forward_lean -= 0.22F;
    }

    // Root transform (includes dramatic topple collapse during death sequence!).
    wope::Mat4 root_m = wope::mat4_translation(gpos) * wope::mat4_rotation_y(giant.yaw_rad);
    bool death_dither = false;
    wope::u8 death_dither_lvl = 16U;
    if (giant.dying) {
        const wope::f32 dt_t =
            giant_death_anim_.active ? giant_death_anim_.collapse_t
                                     : std::clamp(1.0F - giant.death_timer / 1.60F, 0.0F, 1.0F);
        const wope::f32 collapse_tilt = (dt_t * dt_t) * (wope::kPi * 0.46F);
        const wope::f32 collapse_squash = 1.0F - 0.55F * wope::smoothstep(0.45F, 1.0F, dt_t);
        root_m = wope::mat4_translation({gpos.x, std::max(0.0F, 0.25F * (1.0F - dt_t)), gpos.z}) *
                 wope::mat4_rotation_y(giant.yaw_rad) * wope::mat4_rotation_x(-collapse_tilt) *
                 wope::mat4_scale({1.0F, collapse_squash, 1.0F});
        if (dt_t > 0.68F) {
            death_dither = true;
            death_dither_lvl = static_cast<wope::u8>(
                std::clamp(static_cast<int>((1.0F - (dt_t - 0.68F) / 0.32F) * 14.0F), 2, 14));
        }
    }

    const bool hit_flash = giant.hit_flash_timer > 0.0F;
    const wope::Color body_tint =
        hit_flash ? wope::Color{255U, 206U, 184U, 255U} : wope::Color{255U, 255U, 255U, 255U};
    const wope::Color giant_rim{255U, 84U, 62U, 255U};

    const auto draw_part = [&](const wope::Mesh3D& mesh, const wope::Mat4& model,
                               wope::f32 spec = 0.28F) {
        rasterizer_.draw_mesh(mesh, wope::DrawParams3D{
                                        .model = model,
                                        .tint = body_tint,
                                        .specular_strength = spec,
                                        .shininess = 18.0F,
                                        .dither_stipple = death_dither,
                                        .dither_level = death_dither_lvl,
                                        .emissive = hit_flash ? 0.55F : 0.0F,
                                        .rim_strength = 0.48F,
                                        .rim_color = giant_rim,
                                    });
    };

    const auto& gm = assets_.giant_enemy;
    constexpr wope::f32 kHipY = 1.18F;
    const wope::Mat4 pelvis_m = root_m * wope::mat4_translation({0.0F, kHipY + bob_y, 0.0F});
    draw_part(gm.pelvis, pelvis_m, 0.24F);

    // Left & Right articulated legs (hip -> thigh -> knee -> shin_foot).
    const auto draw_leg = [&](wope::f32 side, wope::f32 hip_ang, wope::f32 knee_ang) {
        const wope::Mat4 thigh_m =
            pelvis_m * wope::mat4_translation({side * 0.42F, -0.02F, 0.0F}) *
            wope::mat4_rotation_x(hip_ang);
        draw_part(gm.thigh, thigh_m, 0.28F);

        const wope::Mat4 shin_m =
            thigh_m * wope::mat4_translation({0.0F, -0.58F, 0.0F}) *
            wope::mat4_rotation_x(knee_ang);
        draw_part(gm.shin_foot, shin_m, 0.34F);
    };
    draw_leg(-1.0F, left_leg, left_knee);
    draw_leg(1.0F, right_leg, right_knee);

    // Massive dreadnought torso (forward running lean + counter torso twist + hit stagger recoil).
    const wope::Mat4 torso_m =
        pelvis_m * wope::mat4_translation({0.0F, 0.14F, 0.0F}) *
        wope::mat4_rotation_y(torso_twist) * wope::mat4_rotation_x(-(forward_lean + hit_recoil));
    draw_part(gm.torso, torso_m, 0.36F);

    // Dreadnought helmet + glowing crimson emissive visor!
    const wope::Mat4 head_m =
        torso_m * wope::mat4_translation({0.0F, 0.98F, -0.04F}) *
        wope::mat4_rotation_y(-torso_twist * 0.55F);
    draw_part(gm.head, head_m, 0.36F);

    const wope::f32 visor_pulse = 0.85F + 0.15F * std::sin(anim_time_ * 10.0F);
    const wope::Color visor_tint{
        255U,
        static_cast<wope::u8>(std::clamp(static_cast<int>(70.0F * visor_pulse), 30, 140)),
        static_cast<wope::u8>(std::clamp(static_cast<int>(56.0F * visor_pulse), 24, 120)),
        255U,
    };
    rasterizer_.draw_mesh(gm.visor, wope::DrawParams3D{
                                        .model = head_m,
                                        .tint = visor_tint,
                                        .unlit = true,
                                        .dither_stipple = death_dither,
                                        .dither_level = death_dither_lvl,
                                        .emissive = 1.0F,
                                    });

    // Left & Right articulated arms (shoulder pauldron -> upper_arm -> forearm gauntlet).
    const auto draw_arm = [&](wope::f32 side, const wope::Mesh3D& pauldron, wope::f32 arm_ang,
                              wope::f32 elbow_ang) {
        const wope::Mat4 shoulder_m =
            torso_m * wope::mat4_translation({side * 0.88F, 0.78F, 0.0F}) *
            wope::mat4_rotation_x(arm_ang * 0.35F);
        draw_part(pauldron, shoulder_m, 0.38F);

        const wope::Mat4 upper_m =
            torso_m * wope::mat4_translation({side * 0.90F, 0.72F, 0.0F}) *
            wope::mat4_rotation_x(arm_ang) * wope::mat4_rotation_z(side * 0.10F);
        draw_part(gm.upper_arm, upper_m, 0.28F);

        const wope::Mat4 fore_m =
            upper_m * wope::mat4_translation({0.0F, -0.52F, 0.0F}) *
            wope::mat4_rotation_x(elbow_ang);
        draw_part(gm.forearm, fore_m, 0.36F);
    };
    draw_arm(-1.0F, gm.shoulder_l, left_arm, left_elbow);
    draw_arm(1.0F, gm.shoulder_r, right_arm, right_elbow);

    if (debug_wireframes_) {
        const wope::Vec3 bmin = sim_to_world_pos(giant.sim_pos.x - giant.radius,
                                                 giant.sim_pos.y - giant.radius, 0.0F);
        const wope::Vec3 bmax = sim_to_world_pos(giant.sim_pos.x + giant.radius,
                                                 giant.sim_pos.y + giant.radius, 2.75F);
        rasterizer_.draw_aabb_wireframe(bmin, bmax, kColRed);
    }
}

void TankU3DRenderer::render(const entt::registry& registry, const TankU3DStateComponent& state) {
    rebuild_terrain_if_needed(registry, state);

    const StageTheme3D theme = stage_theme(state.stage_index);
    rasterizer_.set_camera(camera_rig_.build_camera());
    rasterizer_.set_light(theme.light);
    rasterizer_.clear_point_lights();

    // Register Giant Enemy's glowing crimson visor point light first (highest priority).
    if (state.giant.active && state.giant.alive && !state.giant.dying) {
        const wope::Vec3 gpos =
            sim_to_world_pos(state.giant.sim_pos.x, state.giant.sim_pos.y, 2.35F);
        const wope::f32 visor_flicker = 1.25F + 0.25F * std::sin(anim_time_ * 9.0F);
        (void)rasterizer_.add_point_light(wope::PointLight3D{
            .position = gpos,
            .color = {255U, 46U, 42U, 255U},
            .radius = 8.2F,
            .intensity = visor_flicker,
        });
    }

    // Register transient explosion & muzzle flash dynamic point lights.
    for (const auto& tl : transient_lights_) {
        const wope::f32 remain = std::clamp(1.0F - tl.life / tl.max_life, 0.0F, 1.0F);
        if (remain <= 0.02F) {
            continue;
        }
        (void)rasterizer_.add_point_light(wope::PointLight3D{
            .position = tl.pos,
            .color = tl.color,
            .radius = tl.radius,
            .intensity = tl.intensity * remain,
        });
    }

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

    // 1.5. Ground Scorch Decals, Rubble, Footprints & Expanding Blast Shockwave Rings.
    decals_.render(rasterizer_);
    shockwaves_.render(rasterizer_);

    // 1.6. Alive Destructible Props & Multi-Stage Collapsing Props/Bricks!
    render_destructible_props(state);
    render_active_destructions();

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
                                  .rim_strength = eagle.destroyed ? 0.0F : 0.25F,
                                  .rim_color = kColGoldLight,
                              });
    }

    // 3. Tanks (with spring pitch recoil, turn lean, hit wobble, rim lighting & muzzle flash!).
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

        const TankAnimState3D* ta = find_tank_anim(tank.sim_id);
        const wope::f32 pitch_rad =
            (ta != nullptr) ? std::clamp(ta->pitch_spring.value * 0.24F, -0.22F, 0.26F) : 0.0F;
        const wope::f32 roll_rad =
            (ta != nullptr) ? std::clamp(ta->roll_spring.value * 0.16F, -0.20F, 0.20F) : 0.0F;
        const bool hit_flash = (ta != nullptr && ta->hit_flash_timer > 0.0F);

        const wope::Mat4 tread_mat =
            wope::mat4_translation({wpos.x, bob_y, wpos.z}) * wope::mat4_rotation_y(yaw);
        const wope::Mat4 body_mat = tread_mat * wope::mat4_rotation_x(pitch_rad) *
                                    wope::mat4_rotation_z(roll_rad);
        const wope::Color rim_col = tank_rim_color(tank);

        // Animated treads (stay grounded while upper hull pitches/leans).
        rasterizer_.draw_mesh(mesh.treads,
                              wope::DrawParams3D{
                                  .model = tread_mat,
                                  .texture = assets_.tread_tex[tank.anim_frame & 1U].view(),
                                  .tint = wope::Color{236U, 238U, 244U, 255U},
                              });
        // Armored hull with spring pitch/roll & rim light.
        rasterizer_.draw_mesh(mesh.hull, wope::DrawParams3D{
                                             .model = body_mat,
                                             .tint = hit_flash ? kColWhite : pal.primary,
                                             .specular_strength = 0.24F,
                                             .shininess = 16.0F,
                                             .emissive = hit_flash ? 0.45F : 0.0F,
                                             .rim_strength = 0.28F,
                                             .rim_color = rim_col,
                                         });
        // Turret cupola.
        rasterizer_.draw_mesh(mesh.turret, wope::DrawParams3D{
                                               .model = body_mat,
                                               .tint = hit_flash ? kColWhite : pal.highlight,
                                               .specular_strength = 0.32F,
                                               .shininess = 20.0F,
                                               .emissive = hit_flash ? 0.45F : 0.0F,
                                               .rim_strength = 0.30F,
                                               .rim_color = rim_col,
                                           });
        // Cannon barrel with recoil kickback along local +Z!
        const wope::f32 recoil_t = std::clamp(tank.recoil_timer / 0.14F, 0.0F, 1.0F);
        const wope::Mat4 barrel_mat =
            body_mat * wope::mat4_translation({0.0F, 0.0F, recoil_t * 0.24F});
        rasterizer_.draw_mesh(mesh.barrel, wope::DrawParams3D{
                                               .model = barrel_mat,
                                               .tint = pal.highlight,
                                               .specular_strength = 0.35F,
                                               .shininess = 24.0F,
                                               .rim_strength = 0.26F,
                                               .rim_color = rim_col,
                                           });

        // Glowing 3D muzzle flash cone at barrel tip!
        if (ta != nullptr && ta->muzzle_flash_timer > 0.0F) {
            const wope::f32 mf_s = 0.70F + 0.65F * (ta->muzzle_flash_timer / 0.075F);
            const wope::Mat4 mf_mat =
                body_mat * wope::mat4_translation({0.0F, 0.74F, -1.28F}) *
                wope::mat4_scale({mf_s, mf_s, mf_s});
            rasterizer_.draw_mesh(assets_.muzzle_flash_mesh, wope::DrawParams3D{
                                                                 .model = mf_mat,
                                                                 .unlit = true,
                                                                 .emissive = 1.0F,
                                                             });
        }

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

    // 3.5. Towering Articulated 3D Giant Enemy Colossus (Stage 4)!
    render_giant_enemy(state.giant);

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
                                  .emissive = 1.0F,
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
                                  .rim_strength = 0.35F,
                                  .rim_color = kColGoldLight,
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
                                                           .emissive = (t < 0.55F) ? 0.65F : 0.20F,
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
                                                              .emissive = 1.0F,
                                                          });
        }
    }

    // 8. 3D Presentation Particles (debris, rising Bayer-fading smoke plumes, embers) & Spark Streaks.
    particles_.render(rasterizer_);
    spark_streaks_.render(rasterizer_);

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
                                                       .dither_level = 6U,
                                                       .dither_phase = static_cast<wope::u8>(ring.frame),
                                                       .write_depth = false,
                                                   });
    }

    // 11. Crisp 3D Post-FX: silhouette depth outlines, atmospheric vignette, pursuit danger & hit flash.
    rasterizer_.apply_depth_outline(0.014F, wope::Color{12U, 14U, 20U, 255U}, 0.995F);
    rasterizer_.apply_bayer_vignette((state.stage_index == 3U) ? 0.26F : 0.14F,
                                     wope::Color{10U, 10U, 16U, 255U}, 0.56F);

    if (state.phase == GamePhase::Playing && pursuit_danger_01_ > 0.05F &&
        state.giant.active && state.giant.alive) {
        const wope::f32 pulse = 0.65F + 0.35F * std::sin(anim_time_ * (7.0F + 6.0F * pursuit_danger_01_));
        rasterizer_.apply_bayer_vignette(pursuit_danger_01_ * 0.40F * pulse,
                                         wope::Color{165U, 22U, 28U, 255U}, 0.74F);
    }

    if (flash_strength_ > 0.01F) {
        rasterizer_.apply_color_flash(flash_color_, flash_strength_);
    }
}

}  // namespace tank_u_3d
