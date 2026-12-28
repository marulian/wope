#include "f1_3d_renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "wope/ecs/components/transform.hpp"

namespace f1_racer_3d {

namespace {

constexpr wope::f32 kTwoPi = 6.28318530F;
constexpr wope::usize kMaxSkidMarks = 520U;

[[nodiscard]] bool is_valid_bird_perch_3d(const f1_racer::TrackData& track,
                                          const f1_racer::SplineSample& smp,
                                          wope::Vec2 pos) noexcept {
    if (smp.is_bridge) {
        return false;
    }
    const f1_racer::TrackTheme theme = track.palette.theme;
    if ((theme == f1_racer::TrackTheme::Islands || theme == f1_racer::TrackTheme::Beach) &&
        track.land_signed_distance(pos) > -2.0F) {
        return false;
    }
    if ((theme == f1_racer::TrackTheme::Park || theme == f1_racer::TrackTheme::Forest ||
         theme == f1_racer::TrackTheme::Desert) &&
        !track.feature_zones.empty() && track.feature_signed_distance(pos) < 4.0F) {
        return false;
    }
    return true;
}

void seed_birds_3d(f1_racer::RaceStateComponent& state, const f1_racer::TrackData& track,
                   wope::DeterministicRng& rng) {
    state.birds.clear();
    if (track.samples.empty() || track.total_length <= 50.0F) {
        return;
    }
    const f1_racer::TrackTheme theme = track.palette.theme;
    if (theme == f1_racer::TrackTheme::Galaxy || theme == f1_racer::TrackTheme::Volcano) {
        return;
    }

    const auto wp = f1_racer::get_weather_params(state.weather);
    const wope::u32 perched_count =
        (theme == f1_racer::TrackTheme::Clouds) ? 0U : wp.perched_bird_count;
    const wope::u32 sky_count =
        (theme == f1_racer::TrackTheme::Clouds) ? (wp.sky_bird_count + 4U) : wp.sky_bird_count;

    for (wope::u32 i = 0U; i < perched_count; ++i) {
        const wope::f32 frac =
            (static_cast<wope::f32>(i) + 0.35F + rng.next_unit_f32() * 0.35F) /
            static_cast<wope::f32>(perched_count);
        const f1_racer::SplineSample smp = track.sample_at_distance(frac * track.total_length);
        const wope::f32 side = (i & 1U) == 0U ? 1.0F : -1.0F;
        const wope::f32 dist = track.road_half_width + 6.0F + rng.next_unit_f32() * 24.0F;
        const wope::Vec2 pos = smp.pos + smp.normal * (side * dist);
        if (!is_valid_bird_perch_3d(track, smp, pos)) {
            continue;
        }
        state.birds.push_back(f1_racer::AmbientBird{
            .pos = pos,
            .vel = {0.0F, 0.0F},
            .flap_phase = rng.next_unit_f32() * kTwoPi,
            .altitude = 0.0F,
            .peck_timer = rng.next_unit_f32() * 2.5F,
            .state = f1_racer::BirdState::Perched,
            .crossing = false,
            .tint = static_cast<wope::u8>((theme == f1_racer::TrackTheme::Beach ||
                                           theme == f1_racer::TrackTheme::Islands)
                                              ? 0U
                                              : (i % 3U)),
        });
    }

    for (wope::u32 i = 0U; i < sky_count; ++i) {
        const wope::f32 px = rng.next_unit_f32() * static_cast<wope::f32>(f1_racer::kTrackWidth);
        const wope::f32 py = rng.next_unit_f32() * static_cast<wope::f32>(f1_racer::kTrackHeight);
        const wope::f32 ang = rng.next_unit_f32() * kTwoPi;
        const wope::f32 spd = 34.0F + rng.next_unit_f32() * 22.0F;
        state.birds.push_back(f1_racer::AmbientBird{
            .pos = {px, py},
            .vel = {std::cos(ang) * spd, std::sin(ang) * spd},
            .flap_phase = rng.next_unit_f32() * kTwoPi,
            .altitude = 12.0F + rng.next_unit_f32() * 6.0F,
            .peck_timer = 0.0F,
            .state = f1_racer::BirdState::Flying,
            .crossing = true,
            .tint = static_cast<wope::u8>((theme == f1_racer::TrackTheme::Beach ||
                                           theme == f1_racer::TrackTheme::Islands)
                                              ? 0U
                                              : (i % 2U)),
        });
    }
}

[[nodiscard]] wope::Color theme_cluster_tint(f1_racer::TrackTheme theme) noexcept {
    switch (theme) {
        case f1_racer::TrackTheme::Arctic:
            return {196U, 232U, 255U, 255U};
        case f1_racer::TrackTheme::Volcano:
            return {255U, 134U, 34U, 255U};
        case f1_racer::TrackTheme::Galaxy:
            return {214U, 102U, 255U, 255U};
        case f1_racer::TrackTheme::Clouds:
            return {250U, 214U, 72U, 255U};
        case f1_racer::TrackTheme::Beach:
        case f1_racer::TrackTheme::Islands:
            return {248U, 118U, 88U, 255U};
        case f1_racer::TrackTheme::Desert:
            return {94U, 174U, 82U, 255U};
        default:
            return {246U, 214U, 72U, 255U};
    }
}

[[nodiscard]] wope::f32 dist_sq_xz(wope::Vec3 a, wope::Vec3 b) noexcept {
    const wope::f32 dx = a.x - b.x;
    const wope::f32 dz = a.z - b.z;
    return dx * dx + dz * dz;
}

}  // namespace

void F1Racer3DRenderer::initialize(wope::u32 width, wope::u32 height) {
    rasterizer_.resize(width, height);
    assets_ = build_f1_asset_library_3d();
    camera_rig_.set_blend_speed(7.5F);
    camera_rig_.set_shake_params(0.55F, 2.2F);
    camera_rig_.set_target_preset(camera_preset_params(preset_, zoom_));
    camera_rig_.snap_to_target();
    clear_fx();
}

void F1Racer3DRenderer::load_circuit(const f1_racer::TrackData& track,
                                     f1_racer::WeatherType weather, bool force_rebuild) {
    if (!force_rebuild && has_scene_ && scene_.circuit_id == track.id &&
        scene_.weather == weather) {
        clear_fx();
        prev_broken_.assign(track.destructibles.size(), 0U);
        destructible_anims_.assign(track.destructibles.size(), DestructibleAnimInstance3D{});
        snap_all();
        return;
    }

    scene_ = build_circuit_scene_3d(track, weather);
    has_scene_ = true;
    clear_fx();
    prev_broken_.assign(track.destructibles.size(), 0U);
    destructible_anims_.assign(track.destructibles.size(), DestructibleAnimInstance3D{});
    snap_all();

    if (!track.samples.empty()) {
        const auto s0 = track.sample_at_distance(0.0F);
        camera_rig_.set_anchor_focus(sim_to_world_pos(s0.pos, 0.0F));
        camera_rig_.snap_to_target();
    }
}

void F1Racer3DRenderer::clear_fx() noexcept {
    particles_.clear();
    shockwaves_.clear();
    decals_.clear();
    spark_streaks_.clear();
    total_particles_emitted_ = 0ULL;
    skids_.clear();
    skid_write_idx_ = 0U;
    wheel_spin_.fill(0.0F);
    steer_visual_.fill(0.0F);
    car_anims_.fill(CarAnimState3D{});
    last_skid_valid_.fill(false);
    prev_destroyed_.fill(false);
    for (auto& da : destructible_anims_) {
        da = DestructibleAnimInstance3D{};
    }
    std::fill(prev_broken_.begin(), prev_broken_.end(), 0U);
    impact_flash_strength_ = 0.0F;
    speed_vignette_level_ = 0.0F;
    env_smoke_timer_ = 0.0F;
    smooth_look_ahead_ = {0.0F, 0.0F, 0.0F};
    smooth_focus_y_ = 0.25F;
    zoom_ = f1_racer::kSpeedZoomStartZoom;
    camera_rig_.set_target_preset(camera_preset_params(preset_, zoom_));
    camera_rig_.clear_trauma();
    snap_all();
}

void F1Racer3DRenderer::trigger_impact_flash(wope::f32 strength, wope::Color tint) noexcept {
    if (!std::isfinite(strength) || strength <= 0.0F) {
        return;
    }
    const wope::f32 clamped = std::clamp(strength, 0.0F, 0.85F);
    if (clamped >= impact_flash_strength_) {
        impact_flash_strength_ = clamped;
        impact_flash_tint_ = tint;
    }
}

wope::usize F1Racer3DRenderer::active_destruction_count() const noexcept {
    wope::usize count = 0U;
    for (const auto& inst : destructible_anims_) {
        if (inst.anim.active) {
            ++count;
        }
    }
    return count;
}

void F1Racer3DRenderer::snap_all() noexcept {
    for (auto& p : prev_cars_) {
        p = PrevCarVisualState{};
        p.snap = true;
    }
    curr_visual_y_.fill(0.0F);
    curr_visual_y_pos_.fill({0.0F, 0.0F});
    curr_visual_y_valid_.fill(false);
    for (auto& anim : car_anims_) {
        anim.cached_decel = 0.0F;
        anim.prev_speed_valid = false;
    }
    snap_camera_next_ = true;
    camera_fixed_stepped_ = false;
    camera_rig_.capture_previous();
}

void F1Racer3DRenderer::capture_previous_state(const entt::registry& registry) noexcept {
    camera_rig_.capture_previous();

    auto view = registry.view<const wope::components::TransformComponent,
                              const f1_racer::CarIdentityComponent,
                              const f1_racer::CarPhysicsComponent>();
    for (auto e : view) {
        const auto& tf = view.get<const wope::components::TransformComponent>(e);
        const auto& id = view.get<const f1_racer::CarIdentityComponent>(e);
        const auto& phys = view.get<const f1_racer::CarPhysicsComponent>(e);
        const wope::usize ci = static_cast<wope::usize>(id.car_index % f1_racer::kCarCount);
        auto& prev = prev_cars_[ci];
        prev.prev_pos = {tf.position.x, tf.position.y};
        prev.prev_heading = phys.heading;
        prev.prev_layer = phys.layer;
        if (curr_visual_y_valid_[ci] &&
            wope::distance_sq(curr_visual_y_pos_[ci], prev.prev_pos) < 1.0e-4F) {
            prev.prev_visual_y = curr_visual_y_[ci];
            prev.prev_visual_y_valid = true;
        } else {
            prev.prev_visual_y_valid = false;
        }
        prev.snap = false;
    }
}

CarVisualPose3D F1Racer3DRenderer::interpolated_car_pose(entt::entity entity,
                                                         const entt::registry& registry,
                                                         const f1_racer::TrackData& track,
                                                         wope::f32 alpha) const noexcept {
    CarVisualPose3D out{};
    if (entity == entt::null || !registry.valid(entity) ||
        !registry.all_of<wope::components::TransformComponent, f1_racer::CarIdentityComponent,
                         f1_racer::CarPhysicsComponent>(entity)) {
        return out;
    }

    const auto& tf = registry.get<const wope::components::TransformComponent>(entity);
    const auto& id = registry.get<const f1_racer::CarIdentityComponent>(entity);
    const auto& phys = registry.get<const f1_racer::CarPhysicsComponent>(entity);
    const wope::usize ci = static_cast<wope::usize>(id.car_index % f1_racer::kCarCount);
    const wope::Vec2 curr_pos{tf.position.x, tf.position.y};
    const wope::f32 t = std::isfinite(alpha) ? std::clamp(alpha, 0.0F, 1.0F) : 1.0F;

    constexpr wope::f32 kTeleportSim = kTeleportSnapWorldUnits / kWorldScale;
    constexpr wope::f32 kTeleportSimSq = kTeleportSim * kTeleportSim;

    const auto& prev = prev_cars_[ci];
    const bool do_snap =
        prev.snap || (wope::distance_sq(prev.prev_pos, curr_pos) > kTeleportSimSq);

    if (do_snap) {
        out.pos = curr_pos;
        out.heading = phys.heading;
        out.layer = phys.layer;
        out.base_y = world_deck_y(track, out.pos, out.layer, &out.pitch, out.heading);
        return out;
    }

    out.pos = wope::lerp(prev.prev_pos, curr_pos, t);
    out.heading = wope::components::interpolate_heading(prev.prev_heading, phys.heading, t);
    out.layer = (t < 0.5F) ? prev.prev_layer : phys.layer;

    const wope::f32 eval_y = world_deck_y(track, out.pos, out.layer, &out.pitch, out.heading);
    if (prev.prev_visual_y_valid && curr_visual_y_valid_[ci] &&
        wope::distance_sq(curr_visual_y_pos_[ci], curr_pos) < 1.0e-4F) {
        out.base_y = prev.prev_visual_y + (curr_visual_y_[ci] - prev.prev_visual_y) * t;
    } else {
        out.base_y = eval_y;
    }
    return out;
}

void F1Racer3DRenderer::snap_camera_to_state(const entt::registry& registry,
                                             const f1_racer::TrackData& track,
                                             const f1_racer::RaceStateComponent& state,
                                             entt::entity local_car) noexcept {
    const bool menu_showcase = (state.phase == f1_racer::RacePhase::CircuitSelect ||
                                state.phase == f1_racer::RacePhase::MultiplayerLobby);
    if (menu_showcase) {
        wope::Vec3 focus{kWorldWidth * 0.5F, 0.4F, kWorldDepth * 0.5F};
        if (!track.samples.empty()) {
            const auto s0 = track.sample_at_distance(0.0F);
            focus = sim_to_world_pos(s0.pos, 0.4F);
        }
        wope::OrbitCameraPreset3D showcase{};
        showcase.pitch_deg = 48.0F;
        showcase.yaw_deg = std::sin(visual_clock_ * 0.38F) * 26.0F;
        showcase.distance = 31.0F;
        showcase.fov_deg = 43.0F;
        showcase.follow_weight = 0.0F;
        showcase.near_z = 2.0F;
        showcase.far_z = 200.0F;
        camera_rig_.set_anchor_focus(focus);
        camera_rig_.set_target_preset(showcase);
        camera_rig_.snap_to_target();
        snap_camera_next_ = false;
        return;
    }

    if (local_car != entt::null && registry.valid(local_car) &&
        registry.all_of<wope::components::TransformComponent, f1_racer::CarPhysicsComponent>(
            local_car)) {
        const auto& tf = registry.get<const wope::components::TransformComponent>(local_car);
        const auto& phys = registry.get<const f1_racer::CarPhysicsComponent>(local_car);
        const wope::Vec2 local_sim{tf.position.x, tf.position.y};
        const wope::f32 speed = wope::length(phys.velocity);
        zoom_ = f1_racer::compute_speed_camera_zoom(speed);
        smooth_focus_y_ = world_deck_y(track, local_sim, phys.layer) + 0.25F;
        smooth_look_ahead_ = {
            std::clamp(phys.velocity.x * 0.20F * kWorldScale, -4.6F, 4.6F),
            0.0F,
            std::clamp(phys.velocity.y * 0.20F * kWorldScale, -3.6F, 3.6F),
        };
        const wope::Vec3 focus = sim_to_world_pos(local_sim, smooth_focus_y_) + smooth_look_ahead_;
        camera_rig_.set_anchor_focus(focus);
        camera_rig_.set_target_preset(camera_preset_params(preset_, zoom_));
        camera_rig_.snap_to_target();
        snap_camera_next_ = false;
    }
}

void F1Racer3DRenderer::set_camera_preset(CameraViewPreset3D preset, bool snap) noexcept {
    preset_ = preset;
    camera_rig_.set_target_preset(camera_preset_params(preset_, zoom_));
    if (snap) {
        camera_rig_.snap_to_target();
    }
}

void F1Racer3DRenderer::cycle_camera_preset() noexcept {
    const wope::u32 next =
        (static_cast<wope::u32>(preset_) + 1U) % static_cast<wope::u32>(CameraViewPreset3D::Count);
    set_camera_preset(static_cast<CameraViewPreset3D>(next), false);
}

void F1Racer3DRenderer::set_zoom(wope::f32 zoom) noexcept {
    zoom_ = std::clamp(zoom, f1_racer::kMinCameraZoom, f1_racer::kMaxCameraZoom);
    camera_rig_.set_target_preset(camera_preset_params(preset_, zoom_));
}

void F1Racer3DRenderer::add_skid_mark(wope::Vec3 pos, wope::f32 yaw, wope::f32 pitch,
                                      wope::Color color) {
    const SkidMark3D mark{.pos = pos, .yaw = yaw, .pitch = pitch, .color = color};
    if (skids_.size() < kMaxSkidMarks) {
        skids_.push_back(mark);
    } else {
        skids_[skid_write_idx_] = mark;
        skid_write_idx_ = (skid_write_idx_ + 1U) % kMaxSkidMarks;
    }
}

void F1Racer3DRenderer::update_birds(wope::f32 dt, const entt::registry& registry,
                                     const f1_racer::TrackData& track,
                                     f1_racer::RaceStateComponent& state) {
    const auto wp = f1_racer::get_weather_params(state.weather);
    if (wp.perched_bird_count + wp.sky_bird_count == 0U) {
        state.birds.clear();
        return;
    }
    if (state.birds.empty()) {
        seed_birds_3d(state, track, bird_rng_);
    }

    std::array<wope::Vec2, f1_racer::kCarCount> car_positions{};
    wope::usize car_count = 0U;
    auto view = registry.view<const wope::components::TransformComponent,
                              const f1_racer::CarIdentityComponent>();
    for (auto e : view) {
        if (car_count < f1_racer::kCarCount) {
            const auto& tf = view.get<const wope::components::TransformComponent>(e);
            car_positions[car_count++] = {tf.position.x, tf.position.y};
        }
    }

    constexpr wope::f32 kScareDistSq = 56.0F * 56.0F;
    constexpr wope::f32 kBirdMargin = 48.0F;
    const wope::f32 alt_blend = wope::exp_decay_factor(3.0F, dt);
    for (auto& bird : state.birds) {
        if (bird.state == f1_racer::BirdState::Perched) {
            bird.peck_timer += dt;
            for (wope::usize ci = 0U; ci < car_count; ++ci) {
                const wope::Vec2 away = bird.pos - car_positions[ci];
                const wope::f32 d2 = wope::dot(away, away);
                if (d2 <= kScareDistSq) {
                    const wope::f32 len = std::sqrt(std::max(d2, 0.01F));
                    const wope::Vec2 dir = away / len;
                    const wope::f32 spread = (bird_rng_.next_unit_f32() - 0.5F) * 0.9F;
                    const wope::Vec2 launch_dir = wope::rotate_vec2(dir, spread);
                    const wope::f32 spd = 62.0F + bird_rng_.next_unit_f32() * 30.0F;
                    bird.state = f1_racer::BirdState::Flying;
                    bird.vel = launch_dir * spd;
                    bird.altitude = 1.5F;
                    bird.flap_phase = bird_rng_.next_unit_f32() * kTwoPi;
                    break;
                }
            }
        } else {
            bird.pos += bird.vel * dt;
            const wope::f32 target_alt = bird.crossing ? 14.0F : 11.0F;
            bird.altitude += (target_alt - bird.altitude) * alt_blend;
            bird.flap_phase =
                std::fmod(bird.flap_phase + dt * (bird.crossing ? 9.5F : 15.5F), kTwoPi);

            const bool off_map =
                bird.pos.x < -kBirdMargin ||
                bird.pos.x > static_cast<wope::f32>(f1_racer::kTrackWidth) + kBirdMargin ||
                bird.pos.y < -kBirdMargin ||
                bird.pos.y > static_cast<wope::f32>(f1_racer::kTrackHeight) + kBirdMargin;
            if (off_map) {
                if (bird.crossing) {
                    const wope::u32 edge = bird_rng_.next_u32() & 3U;
                    const wope::f32 rx =
                        bird_rng_.next_unit_f32() * static_cast<wope::f32>(f1_racer::kTrackWidth);
                    const wope::f32 ry =
                        bird_rng_.next_unit_f32() * static_cast<wope::f32>(f1_racer::kTrackHeight);
                    const wope::f32 spd = 34.0F + bird_rng_.next_unit_f32() * 22.0F;
                    if (edge == 0U) {
                        bird.pos = {-24.0F, ry};
                        bird.vel = {spd, (bird_rng_.next_unit_f32() - 0.5F) * 20.0F};
                    } else if (edge == 1U) {
                        bird.pos = {static_cast<wope::f32>(f1_racer::kTrackWidth) + 24.0F, ry};
                        bird.vel = {-spd, (bird_rng_.next_unit_f32() - 0.5F) * 20.0F};
                    } else if (edge == 2U) {
                        bird.pos = {rx, -24.0F};
                        bird.vel = {(bird_rng_.next_unit_f32() - 0.5F) * 20.0F, spd};
                    } else {
                        bird.pos = {rx, static_cast<wope::f32>(f1_racer::kTrackHeight) + 24.0F};
                        bird.vel = {(bird_rng_.next_unit_f32() - 0.5F) * 20.0F, -spd};
                    }
                } else if (!track.samples.empty()) {
                    bool placed = false;
                    for (int attempt = 0; attempt < 16; ++attempt) {
                        const auto smp =
                            track.sample_at_distance(bird_rng_.next_unit_f32() * track.total_length);
                        const wope::f32 side = (bird_rng_.next_u32() & 1U) == 0U ? 1.0F : -1.0F;
                        const wope::f32 dist =
                            track.road_half_width + 6.0F + bird_rng_.next_unit_f32() * 24.0F;
                        const wope::Vec2 cand = smp.pos + smp.normal * (side * dist);
                        if (is_valid_bird_perch_3d(track, smp, cand)) {
                            bird.pos = cand;
                            bird.vel = {0.0F, 0.0F};
                            bird.altitude = 0.0F;
                            bird.peck_timer = bird_rng_.next_unit_f32() * 2.0F;
                            bird.state = f1_racer::BirdState::Perched;
                            placed = true;
                            break;
                        }
                    }
                    if (!placed) {
                        bird.crossing = true;
                    }
                }
            }
        }
    }
}

void F1Racer3DRenderer::fixed_update(wope::f32 fixed_dt, const entt::registry& registry,
                                     const f1_racer::TrackData& track,
                                     const f1_racer::RaceStateComponent& state,
                                     entt::entity local_car) {
    const wope::f32 step_dt = std::clamp(fixed_dt, 0.0F, 0.1F);
    const bool paused = (state.phase == f1_racer::RacePhase::Paused);

    // Snapshot active car positions/velocities once for realistic prop impact vectors.
    struct CarKinematics {
        wope::Vec2 pos{};
        wope::Vec2 vel{};
        wope::u8 layer{f1_racer::kTrackLayerGround};
    };
    std::array<CarKinematics, f1_racer::kCarCount> car_kin{};
    wope::usize car_kin_count = 0U;
    {
        auto kin_view = registry.view<const wope::components::TransformComponent,
                                      const f1_racer::CarPhysicsComponent>();
        for (auto e : kin_view) {
            if (car_kin_count < f1_racer::kCarCount) {
                const auto& tf = kin_view.get<const wope::components::TransformComponent>(e);
                const auto& ph = kin_view.get<const f1_racer::CarPhysicsComponent>(e);
                car_kin[car_kin_count++] = CarKinematics{
                    .pos = {tf.position.x, tf.position.y},
                    .vel = ph.velocity,
                    .layer = ph.layer,
                };
            }
        }
    }

    // 1. Detect newly broken destructible props -> launch/topple/shatter animation + VFX + smoke.
    if (state.destructibles_broken.size() == track.destructibles.size()) {
        if (destructible_anims_.size() != track.destructibles.size()) {
            destructible_anims_.assign(track.destructibles.size(), DestructibleAnimInstance3D{});
        }
        if (prev_broken_.size() != state.destructibles_broken.size()) {
            prev_broken_ = state.destructibles_broken;
        } else if (!paused) {
            const wope::Vec3 cam_focus = camera_rig_.current_focus();
            for (wope::usize i = 0U; i < state.destructibles_broken.size(); ++i) {
                if (state.destructibles_broken[i] != 0U && prev_broken_[i] == 0U) {
                    const auto& prop = track.destructibles[i];
                    const wope::f32 prop_y = world_deck_y(track, prop.pos, prop.layer);
                    const wope::Vec3 origin = sim_to_world_pos(prop.pos, prop_y);

                    // Compute impact direction & speed from the nearest colliding car.
                    wope::Vec2 hit_2d{std::cos(prop.heading), std::sin(prop.heading)};
                    wope::f32 impact_spd = 95.0F;
                    wope::f32 best_d2 = 1.0e30F;
                    for (wope::usize ci = 0U; ci < car_kin_count; ++ci) {
                        if (car_kin[ci].layer != prop.layer) {
                            continue;
                        }
                        const wope::f32 d2 = wope::distance_sq(car_kin[ci].pos, prop.pos);
                        if (d2 < best_d2) {
                            best_d2 = d2;
                            const wope::f32 vlen = wope::length(car_kin[ci].vel);
                            if (vlen > 6.0F) {
                                hit_2d = car_kin[ci].vel * (1.0F / vlen);
                                impact_spd = std::clamp(vlen, 45.0F, 220.0F);
                            } else {
                                const wope::Vec2 diff = prop.pos - car_kin[ci].pos;
                                const wope::f32 dl = wope::length(diff);
                                if (dl > 0.1F) {
                                    hit_2d = diff * (1.0F / dl);
                                }
                            }
                        }
                    }

                    const wope::Vec3 hit_dir3{hit_2d.x, 0.0F, hit_2d.y};
                    auto& inst = destructible_anims_[i];
                    inst = DestructibleAnimInstance3D{};
                    inst.origin = origin;
                    inst.kind = prop.kind;

                    const wope::f32 spd_factor = std::clamp(impact_spd / 120.0F, 0.55F, 1.8F);
                    const wope::f32 rand_side = (fx_rng_.next_unit_f32() - 0.5F) * 2.2F;
                    const wope::Vec3 side_dir{-hit_dir3.z, 0.0F, hit_dir3.x};

                    wope::fx::DestructionBurstParams3D burst{};
                    burst.origin = origin + wope::Vec3{0.0F, 0.38F, 0.0F};
                    burst.impact_dir = hit_dir3;

                    wope::f32 smoke_duration = 0.85F;
                    if (prop.kind == f1_racer::kDestructibleCone) {
                        inst.anim.collapse_duration = 0.62F;
                        inst.anim.smoke_interval = 0.25F;
                        smoke_duration = 0.45F;
                        inst.launch_vel = hit_dir3 * (5.8F * spd_factor) + side_dir * rand_side +
                                          wope::Vec3{0.0F, 4.8F * spd_factor, 0.0F};
                        inst.tumble_spin = {9.5F, 6.2F, 8.4F};
                        burst.debris_color_a = {252U, 126U, 26U, 255U};
                        burst.debris_color_b = {246U, 248U, 252U, 255U};
                        burst.smoke_start_color = {188U, 184U, 178U, 255U};
                        burst.smoke_end_color = {224U, 224U, 226U, 255U};
                        burst.debris_count = 7U;
                        burst.smoke_count = 2U;
                        burst.spark_count = 2U;
                        burst.scale = 0.72F;
                    } else if (prop.kind == f1_racer::kDestructibleBollard) {
                        inst.anim.collapse_duration = 0.58F;
                        inst.anim.smoke_interval = 0.24F;
                        smoke_duration = 0.55F;
                        inst.launch_vel = hit_dir3 * (5.4F * spd_factor) + side_dir * rand_side +
                                          wope::Vec3{0.0F, 4.4F * spd_factor, 0.0F};
                        inst.tumble_spin = {8.2F, 5.4F, 9.0F};
                        burst.debris_color_a = {226U, 44U, 38U, 255U};
                        burst.debris_color_b = {246U, 248U, 252U, 255U};
                        burst.smoke_start_color = {182U, 184U, 192U, 255U};
                        burst.smoke_end_color = {226U, 228U, 234U, 255U};
                        burst.debris_count = 8U;
                        burst.smoke_count = 2U;
                        burst.spark_count = 3U;
                        burst.scale = 0.78F;
                    } else if (prop.kind == f1_racer::kDestructibleCrate) {
                        inst.anim.collapse_duration = 0.48F;
                        inst.anim.smoke_interval = 0.18F;
                        smoke_duration = 2.4F;
                        inst.launch_vel = hit_dir3 * (3.6F * spd_factor) + side_dir * (rand_side * 0.6F) +
                                          wope::Vec3{0.0F, 3.0F * spd_factor, 0.0F};
                        inst.tumble_spin = {5.8F, 4.4F, 6.2F};
                        burst.debris_color_a = {174U, 122U, 66U, 255U};
                        burst.debris_color_b = {126U, 86U, 44U, 255U};
                        burst.smoke_start_color = {166U, 148U, 122U, 255U};
                        burst.smoke_end_color = {206U, 198U, 186U, 255U};
                        burst.debris_count = 12U;
                        burst.smoke_count = 6U;
                        burst.spark_count = 4U;
                        burst.scale = 0.96F;
                        shockwaves_.emit(wope::fx::Shockwave3D{
                            .center = origin + wope::Vec3{0.0F, 0.05F, 0.0F},
                            .color = {222U, 188U, 134U, 255U},
                            .end_color = {152U, 122U, 84U, 255U},
                            .start_radius = 0.25F,
                            .end_radius = 2.2F,
                            .max_life = 0.32F,
                            .emissive = 0.35F,
                        });
                        decals_.emit(wope::fx::Decal3D{
                            .center = origin + wope::Vec3{0.0F, 0.025F, 0.0F},
                            .half_extents = {0.72F, 0.72F},
                            .yaw_rad = sim_heading_to_yaw(prop.heading),
                            .color = {88U, 64U, 38U, 255U},
                            .max_life = 14.0F,
                            .base_dither_level = 10U,
                            .shape = wope::fx::DecalShape3D::Disc,
                        });
                    } else if (prop.kind == f1_racer::kDestructibleThemeCluster) {
                        inst.anim.collapse_duration = 0.50F;
                        inst.anim.smoke_interval = 0.20F;
                        smoke_duration = 1.6F;
                        inst.launch_vel = hit_dir3 * (4.0F * spd_factor) + side_dir * (rand_side * 0.7F) +
                                          wope::Vec3{0.0F, 3.2F * spd_factor, 0.0F};
                        inst.tumble_spin = {6.0F, 7.2F, 5.4F};
                        burst.debris_color_a = theme_cluster_tint(track.palette.theme);
                        burst.debris_color_b = {246U, 248U, 252U, 255U};
                        burst.smoke_start_color = burst.debris_color_a;
                        burst.smoke_end_color = {216U, 220U, 228U, 255U};
                        burst.debris_count = 10U;
                        burst.smoke_count = 4U;
                        burst.spark_count = 5U;
                        burst.scale = 0.90F;
                    } else if (prop.kind == f1_racer::kDestructibleTireStack) {
                        inst.anim.collapse_duration = 0.54F;
                        inst.anim.smoke_interval = 0.17F;
                        smoke_duration = 2.7F;
                        inst.launch_vel = hit_dir3 * (4.2F * spd_factor) + side_dir * (rand_side * 0.8F) +
                                          wope::Vec3{0.0F, 3.5F * spd_factor, 0.0F};
                        inst.tumble_spin = {7.4F, 3.8F, 7.8F};
                        burst.debris_color_a = {32U, 34U, 40U, 255U};
                        burst.debris_color_b = {228U, 46U, 38U, 255U};
                        burst.smoke_start_color = {96U, 98U, 108U, 255U};
                        burst.smoke_end_color = {196U, 202U, 212U, 255U};
                        burst.debris_count = 11U;
                        burst.smoke_count = 7U;
                        burst.spark_count = 4U;
                        burst.scale = 1.05F;
                        shockwaves_.emit(wope::fx::Shockwave3D{
                            .center = origin + wope::Vec3{0.0F, 0.05F, 0.0F},
                            .color = {164U, 170U, 184U, 255U},
                            .end_color = {76U, 80U, 92U, 255U},
                            .start_radius = 0.30F,
                            .end_radius = 2.7F,
                            .max_life = 0.36F,
                            .emissive = 0.25F,
                        });
                        decals_.emit(wope::fx::Decal3D{
                            .center = origin + wope::Vec3{0.0F, 0.025F, 0.0F},
                            .half_extents = {0.92F, 0.92F},
                            .yaw_rad = sim_heading_to_yaw(prop.heading),
                            .color = {24U, 26U, 32U, 255U},
                            .max_life = 18.0F,
                            .base_dither_level = 12U,
                            .shape = wope::fx::DecalShape3D::Ring,
                        });
                    } else if (prop.kind == f1_racer::kDestructibleSponsorBoard) {
                        inst.anim.collapse_duration = 0.56F;
                        inst.anim.smoke_interval = 0.22F;
                        smoke_duration = 1.2F;
                        inst.launch_vel = hit_dir3 * (5.2F * spd_factor) + side_dir * rand_side +
                                          wope::Vec3{0.0F, 4.2F * spd_factor, 0.0F};
                        inst.tumble_spin = {10.2F, 5.6F, 7.2F};
                        burst.debris_color_a = {248U, 206U, 42U, 255U};
                        burst.debris_color_b = {226U, 42U, 36U, 255U};
                        burst.smoke_start_color = {210U, 214U, 224U, 255U};
                        burst.smoke_end_color = {242U, 244U, 250U, 255U};
                        burst.debris_count = 10U;
                        burst.smoke_count = 4U;
                        burst.spark_count = 7U;
                        burst.scale = 0.92F;
                        spark_streaks_.emit_burst(origin + wope::Vec3{0.0F, 0.45F, 0.0F},
                                                  hit_dir3 * 0.55F + wope::Vec3{0.0F, 0.5F, 0.0F},
                                                  7U, 8.5F, {255U, 232U, 132U, 255U}, 0.26F);
                    } else {
                        // kDestructibleFuelDrum: dramatic blast ring, scorch decal, spark streaks, point light flash & heavy smoke!
                        inst.anim.collapse_duration = 0.52F;
                        inst.anim.smoke_interval = 0.14F;
                        smoke_duration = 3.6F;
                        inst.flash_timer = 0.40F;
                        inst.launch_vel = hit_dir3 * (4.6F * spd_factor) + side_dir * (rand_side * 0.7F) +
                                          wope::Vec3{0.0F, 5.4F * spd_factor, 0.0F};
                        inst.tumble_spin = {8.8F, 6.4F, 9.6F};
                        burst.debris_color_a = {222U, 38U, 32U, 255U};
                        burst.debris_color_b = {252U, 212U, 46U, 255U};
                        burst.smoke_start_color = {255U, 138U, 36U, 255U};
                        burst.smoke_end_color = {58U, 60U, 68U, 255U};
                        burst.flash_color = {255U, 248U, 186U, 255U};
                        burst.debris_count = 14U;
                        burst.smoke_count = 9U;
                        burst.spark_count = 12U;
                        burst.scale = 1.25F;

                        shockwaves_.emit(wope::fx::Shockwave3D{
                            .center = origin + wope::Vec3{0.0F, 0.08F, 0.0F},
                            .color = {255U, 236U, 118U, 255U},
                            .end_color = {236U, 64U, 22U, 255U},
                            .start_radius = 0.35F,
                            .end_radius = 4.8F,
                            .max_life = 0.46F,
                            .emissive = 1.0F,
                        });
                        decals_.emit(wope::fx::Decal3D{
                            .center = origin + wope::Vec3{0.0F, 0.028F, 0.0F},
                            .half_extents = {1.25F, 1.25F},
                            .yaw_rad = sim_heading_to_yaw(prop.heading),
                            .color = {20U, 18U, 22U, 255U},
                            .max_life = 22.0F,
                            .base_dither_level = 14U,
                            .shape = wope::fx::DecalShape3D::Disc,
                        });
                        spark_streaks_.emit_burst(origin + wope::Vec3{0.0F, 0.45F, 0.0F},
                                                  wope::Vec3{0.0F, 0.75F, 0.0F}, 16U, 11.5F,
                                                  {255U, 224U, 112U, 255U}, 0.34F);

                        const wope::f32 cam_d2 = dist_sq_xz(origin, cam_focus);
                        if (cam_d2 < 34.0F * 34.0F) {
                            const wope::f32 atten =
                                1.0F - std::clamp(std::sqrt(cam_d2) / 34.0F, 0.0F, 1.0F);
                            camera_rig_.add_trauma(0.42F * atten);
                            trigger_impact_flash(0.36F * atten, {255U, 186U, 72U, 255U});
                        }
                    }

                    inst.anim.trigger(hit_dir3.x, hit_dir3.z, smoke_duration);
                    particles_.emit_destruction_burst(burst);
                    total_particles_emitted_ += static_cast<wope::u64>(
                        burst.debris_count + burst.smoke_count + burst.spark_count + 2U);
                } else if (state.destructibles_broken[i] == 0U && prev_broken_[i] != 0U) {
                    destructible_anims_[i] = DestructibleAnimInstance3D{};
                }
                prev_broken_[i] = state.destructibles_broken[i];
            }
        }
    }

    // 2. Step active prop destruction trajectories & lingering progressive-Bayer rising smoke plumes (FPS-invariant).
    if (!paused) {
        for (auto& inst : destructible_anims_) {
            if (!inst.anim.active) {
                continue;
            }
            if (inst.flash_timer > 0.0F) {
                inst.flash_timer = std::max(0.0F, inst.flash_timer - step_dt);
            }
            if (inst.anim.collapse_t < 1.0F) {
                inst.pos_offset += inst.launch_vel * step_dt;
                inst.launch_vel.y -= 15.0F * step_dt;
                if (inst.pos_offset.y < 0.0F) {
                    inst.pos_offset.y = 0.0F;
                    if (inst.launch_vel.y < -0.5F) {
                        inst.launch_vel.y = -inst.launch_vel.y * 0.32F;
                        inst.launch_vel.x *= 0.62F;
                        inst.launch_vel.z *= 0.62F;
                        inst.tumble_spin = inst.tumble_spin * 0.58F;
                    } else {
                        inst.launch_vel.y = 0.0F;
                        inst.launch_vel.x *= 0.80F;
                        inst.launch_vel.z *= 0.80F;
                    }
                }
                inst.tumble_rot += inst.tumble_spin * step_dt;
            }

            if (inst.anim.update(step_dt)) {
                const bool is_fuel = (inst.kind == f1_racer::kDestructibleFuelDrum);
                const bool is_tire = (inst.kind == f1_racer::kDestructibleTireStack);
                wope::fx::SmokePlumeParams3D sp{};
                sp.origin = inst.origin + wope::Vec3{inst.pos_offset.x * 0.25F, 0.22F,
                                                     inst.pos_offset.z * 0.25F};
                if (is_fuel) {
                    const bool hot = inst.anim.smoke_timer > 1.8F;
                    sp.start_color = hot ? wope::Color{246U, 118U, 34U, 255U}
                                         : wope::Color{64U, 64U, 72U, 255U};
                    sp.end_color = {148U, 152U, 160U, 255U};
                    sp.count = 3U;
                    sp.rise_speed = 2.8F;
                    sp.horizontal_speed = 0.95F;
                    sp.start_size = 0.30F;
                    sp.end_size = 0.96F;
                    sp.min_life = 0.85F;
                    sp.max_life = 1.55F;
                    sp.emissive = hot ? 0.35F : 0.0F;
                } else if (is_tire) {
                    sp.start_color = {88U, 92U, 102U, 255U};
                    sp.end_color = {194U, 200U, 210U, 255U};
                    sp.count = 2U;
                    sp.rise_speed = 2.2F;
                    sp.horizontal_speed = 0.85F;
                    sp.start_size = 0.26F;
                    sp.end_size = 0.82F;
                    sp.min_life = 0.72F;
                    sp.max_life = 1.30F;
                } else {
                    sp.start_color = {152U, 144U, 132U, 255U};
                    sp.end_color = {212U, 214U, 218U, 255U};
                    sp.count = 2U;
                    sp.rise_speed = 1.9F;
                    sp.horizontal_speed = 0.70F;
                    sp.start_size = 0.22F;
                    sp.end_size = 0.70F;
                    sp.min_life = 0.62F;
                    sp.max_life = 1.15F;
                }
                particles_.emit_smoke_plume(sp);
                total_particles_emitted_ += static_cast<wope::u64>(sp.count);
            }
        }

        // 3. Ambient animated environment plumes (Volcano vent smoke & Park fountain droplets, FPS-invariant).
        env_smoke_timer_ += step_dt;
        if (env_smoke_timer_ >= 0.24F) {
            env_smoke_timer_ -= 0.24F;
            const wope::Vec3 cam_focus = camera_rig_.current_focus();
            if (scene_.theme == f1_racer::TrackTheme::Volcano) {
                wope::u32 emitted_vents = 0U;
                for (const auto& inst : scene_.props) {
                    if (inst.kind != f1_racer::kPropScenic || emitted_vents >= 3U) {
                        continue;
                    }
                    if (dist_sq_xz(inst.world_pos, cam_focus) > 46.0F * 46.0F) {
                        continue;
                    }
                    const wope::f32 sc =
                        std::clamp(std::max(inst.half_extents_xz.x, inst.half_extents_xz.y) * 0.92F,
                                   0.75F, 1.65F);
                    particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                        .origin = inst.world_pos + wope::Vec3{0.0F, 0.98F * sc, 0.0F},
                        .start_color = {104U, 64U, 46U, 255U},
                        .end_color = {132U, 128U, 136U, 255U},
                        .count = 2U,
                        .rise_speed = 2.6F,
                        .horizontal_speed = 0.85F,
                        .start_size = 0.30F * sc,
                        .end_size = 0.95F * sc,
                        .min_life = 0.95F,
                        .max_life = 1.65F,
                        .spread_xz = 0.28F,
                        .spread_y = 0.14F,
                        .buoyancy = 1.4F,
                        .drag = 1.3F,
                        .emissive = 0.18F,
                    });
                    total_particles_emitted_ += 2ULL;
                    ++emitted_vents;
                }
            } else if (scene_.theme == f1_racer::TrackTheme::Park) {
                wope::u32 emitted_fountains = 0U;
                for (const auto& inst : scene_.props) {
                    if (inst.kind != f1_racer::kPropScenic || inst.variant != 0U ||
                        emitted_fountains >= 2U) {
                        continue;
                    }
                    if (dist_sq_xz(inst.world_pos, cam_focus) > 42.0F * 42.0F) {
                        continue;
                    }
                    const wope::f32 sc =
                        std::clamp(std::max(inst.half_extents_xz.x, inst.half_extents_xz.y) * 0.92F,
                                   0.75F, 1.65F);
                    const wope::f32 ang = fx_rng_.next_unit_f32() * kTwoPi;
                    particles_.emit(wope::fx::Particle3D{
                        .pos = inst.world_pos + wope::Vec3{0.0F, 1.42F * sc, 0.0F},
                        .vel = {std::cos(ang) * 1.15F, 2.3F + fx_rng_.next_unit_f32() * 0.8F,
                                std::sin(ang) * 1.15F},
                        .color = {218U, 244U, 255U, 255U},
                        .size = 0.14F * sc,
                        .life = 0.0F,
                        .max_life = 0.48F,
                        .gravity = 10.5F,
                        .unlit = true,
                        .end_size = 0.06F,
                        .progressive_dither = true,
                        .mesh_kind = wope::fx::particle_mesh::kPuff,
                    });
                    ++total_particles_emitted_;
                    ++emitted_fountains;
                }
            }
        }
    }

    // 4. Per-car fixed-tick elevation cache & FPS-invariant skidmark / tire smoke / collision sparks / exhaust / explosion emission.
    const bool is_rain = (state.weather == f1_racer::WeatherType::Rain);
    auto car_view = registry.view<const wope::components::TransformComponent,
                                  const f1_racer::CarIdentityComponent,
                                  const f1_racer::CarInputComponent,
                                  const f1_racer::CarPhysicsComponent>();
    for (auto e : car_view) {
        const auto& tf = car_view.get<const wope::components::TransformComponent>(e);
        const auto& id = car_view.get<const f1_racer::CarIdentityComponent>(e);
        const auto& in = car_view.get<const f1_racer::CarInputComponent>(e);
        const auto& phys = car_view.get<const f1_racer::CarPhysicsComponent>(e);
        const wope::usize ci = static_cast<wope::usize>(id.car_index % f1_racer::kCarCount);
        auto& anim = car_anims_[ci];

        const wope::Vec2 pos_sim{tf.position.x, tf.position.y};
        wope::f32 car_pitch = 0.0F;
        const wope::f32 base_y =
            world_deck_y(track, pos_sim, phys.layer, &car_pitch, phys.heading);
        curr_visual_y_[ci] = base_y;
        curr_visual_y_pos_[ci] = pos_sim;
        curr_visual_y_valid_[ci] = true;

        if (paused) {
            continue;
        }

        const wope::Vec2 fwd = wope::angle_to_vec2(phys.heading);
        const wope::Vec2 right{-fwd.y, fwd.x};
        const wope::Vec2 rear_l = pos_sim - fwd * 6.4F - right * 4.2F;
        const wope::Vec2 rear_r = pos_sim - fwd * 6.4F + right * 4.2F;
        const wope::f32 rear_y = std::max(0.0F, base_y - std::sin(car_pitch) * 0.80F);

        if (!phys.destroyed) {
            prev_destroyed_[ci] = false;
            const wope::f32 speed_abs = std::abs(phys.forward_speed);
            if (anim.prev_speed_valid && step_dt > 1.0e-4F) {
                anim.cached_decel =
                    std::max(0.0F, (anim.prev_speed - phys.forward_speed) / step_dt);
            } else {
                anim.cached_decel = 0.0F;
            }
            anim.prev_speed = phys.forward_speed;
            anim.prev_speed_valid = true;

            // Detect wall / car-to-car collision impact -> spring recoil wobble + sparks + shockwave + flash!
            const bool hit_triggered =
                (phys.hit_cooldown > anim.prev_hit_cooldown + 0.05F) ||
                (phys.health < anim.prev_health - 0.5F);
            if (hit_triggered) {
                const wope::f32 hit_sign = (fx_rng_.next_u32() & 1U) == 0U ? 1.0F : -1.0F;
                anim.pitch_spring.impulse(-0.65F);
                anim.roll_spring.impulse(hit_sign * 1.15F);
                anim.heave_spring.impulse(0.68F);
                anim.yaw_wobble.impulse(hit_sign * 1.45F);

                const wope::Vec3 hit_world = sim_to_world_pos(pos_sim, base_y + 0.34F);
                const wope::Vec3 spark_bias{-fwd.x * 0.45F, 0.55F, -fwd.y * 0.45F};
                spark_streaks_.emit_burst(hit_world, spark_bias, 10U, 9.5F,
                                          {255U, 234U, 132U, 255U}, 0.28F);
                particles_.emit_sparks(wope::fx::SparkBurstParams3D{
                    .origin = hit_world,
                    .bias_dir = spark_bias,
                    .start_color = {255U, 248U, 196U, 255U},
                    .end_color = {255U, 112U, 28U, 255U},
                    .count = 8U,
                    .min_speed = 4.5F,
                    .max_speed = 9.5F,
                    .size = 0.14F,
                    .end_size = 0.04F,
                    .min_life = 0.18F,
                    .max_life = 0.38F,
                    .emissive = 1.0F,
                });
                total_particles_emitted_ += 8ULL;

                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = sim_to_world_pos(pos_sim, base_y + 0.08F),
                    .color = {255U, 212U, 112U, 255U},
                    .end_color = {255U, 96U, 32U, 255U},
                    .start_radius = 0.35F,
                    .end_radius = 2.6F,
                    .max_life = 0.28F,
                    .emissive = 0.85F,
                });

                if (e == local_car) {
                    trigger_impact_flash(0.30F, {255U, 196U, 104U, 255U});
                }
            }
            anim.prev_hit_cooldown = phys.hit_cooldown;
            anim.prev_health = phys.health;

            // ERS activation or high-speed lift-off exhaust backfire pop!
            if ((phys.ers_active && !anim.prev_ers) ||
                (in.brake > 0.45F && speed_abs > 110.0F && anim.backfire_timer <= 0.0F &&
                 (fx_rng_.next_u32() & 15U) == 0U)) {
                anim.backfire_timer = 0.14F;
                const wope::Vec2 exhaust = pos_sim - fwd * 10.2F;
                spark_streaks_.emit_burst(sim_to_world_pos(exhaust, rear_y + 0.24F),
                                          {-fwd.x * 0.9F, 0.25F, -fwd.y * 0.9F}, 4U, 7.2F,
                                          phys.ers_active ? wope::Color{96U, 238U, 255U, 255U}
                                                          : wope::Color{255U, 198U, 88U, 255U},
                                          0.16F);
            }
            anim.prev_ers = phys.ers_active;

            if (phys.drifting && (phys.surface == f1_racer::SurfaceType::Asphalt ||
                                  phys.surface == f1_racer::SurfaceType::Ice)) {
                const bool far_enough =
                    !last_skid_valid_[ci] ||
                    wope::distance_sq(pos_sim, last_skid_pos_[ci]) >= (3.2F * 3.2F);
                if (far_enough) {
                    const wope::Color scol =
                        (phys.surface == f1_racer::SurfaceType::Ice)
                            ? wope::Color{224U, 242U, 254U, 255U}
                            : (is_rain ? wope::Color{82U, 108U, 134U, 255U}
                                       : wope::Color{24U, 26U, 32U, 255U});
                    const wope::f32 yaw = sim_heading_to_yaw(phys.heading);
                    add_skid_mark(sim_to_world_pos(rear_l, rear_y + 0.032F), yaw, car_pitch, scol);
                    add_skid_mark(sim_to_world_pos(rear_r, rear_y + 0.032F), yaw, car_pitch, scol);
                    last_skid_pos_[ci] = pos_sim;
                    last_skid_valid_[ci] = true;
                }
            }

            // Drift & heavy brake lockup billowing tire smoke plumes!
            const bool brake_lockup =
                (in.brake > 0.55F && speed_abs > 56.0F &&
                 phys.surface == f1_racer::SurfaceType::Asphalt && !is_rain);
            const bool dry_drift =
                (phys.drifting && speed_abs > 44.0F &&
                 phys.surface == f1_racer::SurfaceType::Asphalt && !is_rain);
            if ((dry_drift || brake_lockup) && (fx_rng_.next_u32() & 3U) == 0U) {
                const wope::Vec2 tire_2d = (fx_rng_.next_u32() & 4U) == 0U ? rear_l : rear_r;
                particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                    .origin = sim_to_world_pos(tire_2d, rear_y + 0.14F),
                    .start_color = {210U, 214U, 222U, 255U},
                    .end_color = {240U, 242U, 248U, 255U},
                    .count = 2U,
                    .rise_speed = 1.55F,
                    .horizontal_speed = 0.85F,
                    .start_size = 0.18F,
                    .end_size = 0.56F,
                    .min_life = 0.38F,
                    .max_life = 0.68F,
                    .spread_xz = 0.22F,
                    .spread_y = 0.08F,
                    .buoyancy = 0.85F,
                    .drag = 2.0F,
                });
                total_particles_emitted_ += 2ULL;
            }

            if ((phys.surface == f1_racer::SurfaceType::Gravel ||
                 phys.surface == f1_racer::SurfaceType::Grass) &&
                speed_abs > 32.0F && (fx_rng_.next_u32() & 1U) == 0U) {
                wope::Color dcol = (phys.surface == f1_racer::SurfaceType::Gravel)
                                       ? wope::Color{206U, 188U, 148U, 255U}
                                       : wope::Color{98U, 146U, 74U, 255U};
                if (track.palette.is_ice_track) {
                    dcol = {228U, 242U, 254U, 255U};
                } else if (track.palette.theme == f1_racer::TrackTheme::Desert ||
                           track.palette.theme == f1_racer::TrackTheme::Beach) {
                    dcol = {236U, 204U, 134U, 255U};
                } else if (track.palette.theme == f1_racer::TrackTheme::Volcano) {
                    dcol = {236U, 102U, 38U, 255U};
                } else if (track.palette.theme == f1_racer::TrackTheme::Galaxy) {
                    dcol = {196U, 118U, 254U, 255U};
                }
                const wope::Vec2 spawn_2d = (fx_rng_.next_u32() & 2U) == 0U ? rear_l : rear_r;
                particles_.emit(wope::fx::Particle3D{
                    .pos = sim_to_world_pos(spawn_2d, rear_y + 0.14F),
                    .vel = {-fwd.x * 2.2F + (fx_rng_.next_unit_f32() - 0.5F) * 1.4F,
                            1.4F + fx_rng_.next_unit_f32() * 1.6F,
                            -fwd.y * 2.2F + (fx_rng_.next_unit_f32() - 0.5F) * 1.4F},
                    .spin = {4.0F, 5.0F, 3.0F},
                    .color = dcol,
                    .size = 0.22F,
                    .life = 0.0F,
                    .max_life = 0.42F,
                    .gravity = 6.5F,
                    .unlit = false,
                });
                ++total_particles_emitted_;
            }

            if (is_rain && speed_abs > 46.0F && (fx_rng_.next_u32() & 1U) == 0U) {
                const wope::Vec2 spawn_2d = (fx_rng_.next_u32() & 2U) == 0U ? rear_l : rear_r;
                particles_.emit(wope::fx::Particle3D{
                    .pos = sim_to_world_pos(spawn_2d, rear_y + 0.16F),
                    .vel = {-fwd.x * 3.4F + (fx_rng_.next_unit_f32() - 0.5F) * 1.6F,
                            1.8F + fx_rng_.next_unit_f32() * 1.4F,
                            -fwd.y * 3.4F + (fx_rng_.next_unit_f32() - 0.5F) * 1.6F},
                    .color = {184U, 224U, 250U, 255U},
                    .size = 0.16F,
                    .life = 0.0F,
                    .max_life = 0.26F,
                    .gravity = 9.0F,
                    .unlit = true,
                    .progressive_dither = true,
                    .mesh_kind = wope::fx::particle_mesh::kPuff,
                });
                ++total_particles_emitted_;
            }

            if (phys.ers_active && (fx_rng_.next_u32() & 1U) == 0U) {
                const wope::Vec2 exhaust = pos_sim - fwd * 10.5F;
                particles_.emit(wope::fx::Particle3D{
                    .pos = sim_to_world_pos(exhaust, rear_y + 0.24F),
                    .vel = {-fwd.x * 5.2F + (fx_rng_.next_unit_f32() - 0.5F) * 1.2F,
                            0.6F + fx_rng_.next_unit_f32() * 0.9F,
                            -fwd.y * 5.2F + (fx_rng_.next_unit_f32() - 0.5F) * 1.2F},
                    .color = (fx_rng_.next_u32() & 2U) == 0U ? wope::Color{68U, 232U, 255U, 255U}
                                                            : wope::Color{255U, 198U, 54U, 255U},
                    .size = 0.17F,
                    .life = 0.0F,
                    .max_life = 0.20F,
                    .gravity = 2.0F,
                    .unlit = true,
                    .emissive = 1.0F,
                    .mesh_kind = wope::fx::particle_mesh::kShard,
                });
                ++total_particles_emitted_;
            }

            const wope::f32 hp_ratio =
                phys.max_health > 0.0F ? (phys.health / phys.max_health) : 1.0F;
            if (hp_ratio < 0.45F && (fx_rng_.next_u32() & 3U) == 0U) {
                const bool crit = hp_ratio < 0.25F;
                particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                    .origin = sim_to_world_pos(pos_sim, base_y + 0.45F),
                    .start_color = crit ? wope::Color{56U, 58U, 66U, 255U}
                                        : wope::Color{148U, 154U, 164U, 255U},
                    .end_color = {184U, 188U, 196U, 255U},
                    .count = 1U,
                    .rise_speed = 2.4F,
                    .horizontal_speed = 0.9F,
                    .start_size = crit ? 0.28F : 0.20F,
                    .end_size = crit ? 0.72F : 0.54F,
                    .min_life = 0.52F,
                    .max_life = 0.85F,
                    .spread_xz = 0.16F,
                    .spread_y = 0.10F,
                    .buoyancy = 1.2F,
                    .drag = 1.5F,
                });
                ++total_particles_emitted_;
            }
        } else {
            // Destroyed car: massive 3D debris/smoke burst, blast shockwave, scorch decal, spark streaks & smoldering plume.
            anim.cached_decel = 0.0F;
            anim.prev_speed = 0.0F;
            anim.prev_speed_valid = false;
            if (!prev_destroyed_[ci]) {
                prev_destroyed_[ci] = true;
                const wope::Vec3 wreck_origin = sim_to_world_pos(pos_sim, base_y + 0.45F);
                particles_.emit_burst(wope::fx::ParticleBurstParams3D{
                    .origin = wreck_origin,
                    .color_a = {255U, 224U, 72U, 255U},
                    .color_b = {236U, 72U, 24U, 255U},
                    .count = 24U,
                    .speed = 8.5F,
                    .size = 0.32F,
                    .min_life = 0.45F,
                    .max_life = 0.95F,
                    .gravity = 15.0F,
                    .spread_xz = 0.50F,
                    .spread_y = 0.45F,
                    .unlit = true,
                });
                total_particles_emitted_ += 24ULL;
                particles_.emit_burst(wope::fx::ParticleBurstParams3D{
                    .origin = sim_to_world_pos(pos_sim, base_y + 0.35F),
                    .color_a = {42U, 42U, 48U, 255U},
                    .color_b = {74U, 72U, 76U, 255U},
                    .count = 14U,
                    .speed = 5.5F,
                    .size = 0.28F,
                    .min_life = 0.55F,
                    .max_life = 1.05F,
                    .gravity = 14.0F,
                    .spread_xz = 0.45F,
                    .spread_y = 0.35F,
                    .unlit = false,
                });
                total_particles_emitted_ += 14ULL;

                shockwaves_.emit(wope::fx::Shockwave3D{
                    .center = sim_to_world_pos(pos_sim, base_y + 0.08F),
                    .color = {255U, 242U, 138U, 255U},
                    .end_color = {234U, 62U, 22U, 255U},
                    .start_radius = 0.45F,
                    .end_radius = 5.6F,
                    .max_life = 0.52F,
                    .emissive = 1.0F,
                });
                decals_.emit(wope::fx::Decal3D{
                    .center = sim_to_world_pos(pos_sim, base_y + 0.028F),
                    .half_extents = {1.65F, 1.65F},
                    .yaw_rad = sim_heading_to_yaw(phys.heading),
                    .color = {18U, 16U, 20U, 255U},
                    .max_life = 0.0F,  // Permanent scorch crater until ring-evicted
                    .base_dither_level = 15U,
                    .shape = wope::fx::DecalShape3D::Disc,
                });
                spark_streaks_.emit_burst(wreck_origin, {0.0F, 0.75F, 0.0F}, 18U, 12.0F,
                                          {255U, 232U, 124U, 255U}, 0.40F);

                if (e == local_car) {
                    camera_rig_.add_trauma(0.85F);
                    trigger_impact_flash(0.55F, {255U, 154U, 52U, 255U});
                }
            } else if ((fx_rng_.next_u32() & 3U) == 0U) {
                const bool ember = (fx_rng_.next_u32() & 7U) == 0U;
                particles_.emit_smoke_plume(wope::fx::SmokePlumeParams3D{
                    .origin = sim_to_world_pos(pos_sim, base_y + 0.42F),
                    .start_color = ember ? wope::Color{252U, 134U, 28U, 255U}
                                         : wope::Color{44U, 46U, 54U, 255U},
                    .end_color = {124U, 128U, 136U, 255U},
                    .count = 1U,
                    .rise_speed = 2.6F,
                    .horizontal_speed = 0.85F,
                    .start_size = 0.28F,
                    .end_size = 0.88F,
                    .min_life = 0.65F,
                    .max_life = 1.15F,
                    .spread_xz = 0.22F,
                    .spread_y = 0.10F,
                    .buoyancy = 1.4F,
                    .drag = 1.4F,
                    .emissive = ember ? 0.55F : 0.0F,
                });
                ++total_particles_emitted_;
            }
        }
    }

    // 5. Phase-locked fixed-tick camera tracking during active gameplay (zero car-vs-camera beat jitter).
    const bool menu_showcase = (state.phase == f1_racer::RacePhase::CircuitSelect ||
                                state.phase == f1_racer::RacePhase::MultiplayerLobby);
    if (!menu_showcase && !paused && local_car != entt::null && registry.valid(local_car) &&
        registry.all_of<wope::components::TransformComponent, f1_racer::CarPhysicsComponent>(
            local_car)) {
        if (snap_camera_next_) {
            snap_camera_to_state(registry, track, state, local_car);
        } else {
            const auto& tf = registry.get<const wope::components::TransformComponent>(local_car);
            const auto& phys = registry.get<const f1_racer::CarPhysicsComponent>(local_car);
            const wope::Vec2 local_sim{tf.position.x, tf.position.y};
            const wope::f32 speed = wope::length(phys.velocity);
            zoom_ = f1_racer::step_speed_camera_zoom(zoom_, speed, step_dt);
            const wope::f32 target_focus_y = world_deck_y(track, local_sim, phys.layer) + 0.25F;
            const wope::Vec3 target_ahead{
                std::clamp(phys.velocity.x * 0.20F * kWorldScale, -4.6F, 4.6F),
                0.0F,
                std::clamp(phys.velocity.y * 0.20F * kWorldScale, -3.6F, 3.6F),
            };
            const wope::f32 k_ahead = wope::exp_decay_factor(5.2F, step_dt);
            const wope::f32 k_y = wope::exp_decay_factor(7.5F, step_dt);
            smooth_look_ahead_ = smooth_look_ahead_ + (target_ahead - smooth_look_ahead_) * k_ahead;
            smooth_focus_y_ += (target_focus_y - smooth_focus_y_) * k_y;

            const wope::Vec3 car_w = sim_to_world_pos(local_sim, smooth_focus_y_);
            const wope::Vec3 focus = car_w + smooth_look_ahead_;
            camera_rig_.set_anchor_focus(focus);
            camera_rig_.set_target_preset(camera_preset_params(preset_, zoom_));
            camera_rig_.update(step_dt, &focus);
        }
        camera_fixed_stepped_ = true;
    }
}

void F1Racer3DRenderer::update_visuals(wope::f32 dt, const entt::registry& registry,
                                       const f1_racer::TrackData& track,
                                       f1_racer::RaceStateComponent& state,
                                       entt::entity local_car) {
    const wope::f32 clamped_dt = std::clamp(dt, 0.0F, 0.1F);
    const bool paused = (state.phase == f1_racer::RacePhase::Paused);
    if (!paused) {
        visual_clock_ += clamped_dt;
        state.visual_clock = visual_clock_;
        particles_.update(clamped_dt, 0.05F, 0.32F, 0.72F);
        shockwaves_.update(clamped_dt);
        decals_.update(clamped_dt);
        spark_streaks_.update(clamped_dt, 0.04F, 0.42F);
        if (impact_flash_strength_ > 0.0F) {
            impact_flash_strength_ = std::max(0.0F, impact_flash_strength_ - clamped_dt * 2.8F);
        }
        update_birds(clamped_dt, registry, track, state);

        // Smooth render-rate wheel spin, visual steering, articulated car animations & Spring1D chassis suspension!
        const wope::f32 steer_blend = wope::exp_decay_factor(14.0F, clamped_dt);
        const wope::f32 helmet_blend = wope::exp_decay_factor(11.0F, clamped_dt);
        const bool is_rain = (state.weather == f1_racer::WeatherType::Rain);
        wope::f32 target_vignette = 0.0F;

        auto car_view = registry.view<const f1_racer::CarIdentityComponent,
                                      const f1_racer::CarInputComponent,
                                      const f1_racer::CarPhysicsComponent>();
        for (auto e : car_view) {
            const auto& id = car_view.get<const f1_racer::CarIdentityComponent>(e);
            const auto& in = car_view.get<const f1_racer::CarInputComponent>(e);
            const auto& phys = car_view.get<const f1_racer::CarPhysicsComponent>(e);
            const wope::usize ci = static_cast<wope::usize>(id.car_index % f1_racer::kCarCount);
            auto& anim = car_anims_[ci];

            if (!phys.destroyed) {
                const wope::f32 speed_abs = std::abs(phys.forward_speed);
                const wope::f32 speed_norm = std::clamp(speed_abs / 185.0F, 0.0F, 1.2F);

                wheel_spin_[ci] =
                    std::fmod(wheel_spin_[ci] + phys.forward_speed * clamped_dt * 0.22F, kTwoPi);
                const wope::f32 target_steer = std::clamp(in.steer, -1.0F, 1.0F) * 0.38F;
                steer_visual_[ci] += (target_steer - steer_visual_[ci]) * steer_blend;

                // 1. Pitch spring: braking nose-dive (-) vs throttle/ERS squat (+).
                wope::f32 pitch_target = 0.0F;
                if (in.brake > 0.08F && speed_abs > 10.0F) {
                    pitch_target = -0.095F * std::clamp(in.brake, 0.0F, 1.0F) *
                                   std::clamp(speed_abs / 80.0F, 0.35F, 1.0F);
                } else if (phys.ers_active) {
                    pitch_target = 0.072F;
                } else if (in.throttle > 0.10F) {
                    pitch_target = 0.044F * std::clamp(in.throttle, 0.0F, 1.0F) *
                                   (1.15F - 0.55F * std::min(speed_norm, 1.0F));
                }
                anim.pitch_spring.step(pitch_target, 165.0F, 15.0F, clamped_dt);

                // 2. Roll spring: outward lateral cornering / drift body lean (steering & lateral slip reinforce).
                const wope::f32 lateral_g =
                    std::clamp(-in.steer * speed_norm * 0.115F + phys.lateral_speed * 0.0018F,
                               -0.16F, 0.16F);
                anim.roll_spring.step(lateral_g, 145.0F, 13.5F, clamped_dt);

                // 3. Heave spring: kerb / gravel suspension vibration + aero downforce squat.
                const bool rough_surf = (phys.surface == f1_racer::SurfaceType::Kerb ||
                                         phys.surface == f1_racer::SurfaceType::Gravel ||
                                         phys.surface == f1_racer::SurfaceType::Grass);
                anim.wheel_heave_phase = std::fmod(
                    anim.wheel_heave_phase + clamped_dt * (18.0F + speed_abs * 0.24F), kTwoPi);
                wope::f32 heave_target = -0.022F * std::min(speed_norm, 1.0F);
                if (rough_surf && speed_abs > 18.0F) {
                    const wope::f32 bump_amp =
                        (phys.surface == f1_racer::SurfaceType::Kerb) ? 0.058F : 0.046F;
                    heave_target += std::sin(anim.wheel_heave_phase) * bump_amp *
                                    std::clamp(speed_abs / 90.0F, 0.35F, 1.0F);
                }
                anim.heave_spring.step(heave_target, 210.0F, 16.0F, clamped_dt);

                // 4. Collision yaw wobble spring decays smoothly to 0.
                anim.yaw_wobble.step(0.0F, 185.0F, 12.5F, clamped_dt);

                // 5. DRS rear wing flap actuation: opens smoothly on straights / ERS / slipstream, snaps closed on braking!
                const bool drs_open =
                    (in.brake < 0.08F) &&
                    (phys.ers_active || phys.slipstream_factor > 0.12F ||
                     (phys.forward_speed > 134.0F && std::abs(in.steer) < 0.35F));
                anim.drs_spring.step(drs_open ? 1.0F : 0.0F, 220.0F, 20.0F, clamped_dt);

                // 6. Driver helmet turns into corners & leans outward in sync with lateral G.
                const wope::f32 target_h_yaw = -steer_visual_[ci] * 1.18F;
                const wope::f32 target_h_roll =
                    std::clamp(anim.roll_spring.value * 1.35F, -0.22F, 0.22F);
                anim.helmet_yaw += (target_h_yaw - anim.helmet_yaw) * helmet_blend;
                anim.helmet_roll += (target_h_roll - anim.helmet_roll) * helmet_blend;

                // 7. Glowing hot brake discs heat under heavy braking and cool smoothly (using 60 Hz cached decel).
                const wope::f32 decel = anim.cached_decel;
                if ((in.brake > 0.12F && speed_abs > 14.0F) || decel > 90.0F) {
                    const wope::f32 heat_rate =
                        3.6F * std::max(std::clamp(in.brake, 0.0F, 1.0F),
                                        std::clamp((decel - 70.0F) / 140.0F, 0.0F, 1.0F));
                    anim.brake_heat = std::min(1.0F, anim.brake_heat + clamped_dt * heat_rate);
                } else {
                    anim.brake_heat = std::max(0.0F, anim.brake_heat - clamped_dt * 1.35F);
                }

                // 8. Rear rain / ERS / braking LED light glow & strobe.
                if (in.brake > 0.15F) {
                    anim.rear_light_glow = 1.0F;
                } else if (is_rain || phys.ers_active) {
                    const wope::f32 blink =
                        std::sin(visual_clock_ * 26.0F + static_cast<wope::f32>(ci) * 1.3F);
                    anim.rear_light_glow = (blink > 0.0F) ? 0.95F : 0.20F;
                } else {
                    anim.rear_light_glow = 0.18F;
                }

                if (anim.backfire_timer > 0.0F) {
                    anim.backfire_timer = std::max(0.0F, anim.backfire_timer - clamped_dt);
                }

                if (e == local_car && state.phase == f1_racer::RacePhase::Racing) {
                    const wope::f32 spd_v = std::clamp((speed_abs - 132.0F) / 90.0F, 0.0F, 1.0F);
                    target_vignette = std::clamp(
                        spd_v * 0.22F + (phys.ers_active ? 0.12F : 0.0F) +
                            camera_rig_.trauma() * 0.24F,
                        0.0F, 0.42F);
                }
            } else {
                anim.drs_spring.step(0.0F, 160.0F, 18.0F, clamped_dt);
                anim.brake_heat = std::max(0.0F, anim.brake_heat - clamped_dt * 1.2F);
                anim.rear_light_glow = 0.0F;
                anim.backfire_timer = 0.0F;
                if (e == local_car) {
                    target_vignette = 0.36F;
                }
            }
        }
        speed_vignette_level_ +=
            (target_vignette - speed_vignette_level_) * wope::exp_decay_factor(6.5F, clamped_dt);
    }

    // Smooth render-rate camera for menu showcase, paused overlay, and non-stepping results screen.
    const bool menu_showcase = (state.phase == f1_racer::RacePhase::CircuitSelect ||
                                state.phase == f1_racer::RacePhase::MultiplayerLobby);
    const bool non_stepping_results =
        (!state.is_multiplayer && state.phase == f1_racer::RacePhase::Results);

    if (menu_showcase) {
        wope::Vec3 focus{kWorldWidth * 0.5F, 0.4F, kWorldDepth * 0.5F};
        if (!track.samples.empty()) {
            const auto s0 = track.sample_at_distance(0.0F);
            focus = sim_to_world_pos(s0.pos, 0.4F);
        }
        wope::OrbitCameraPreset3D showcase{};
        showcase.pitch_deg = 48.0F;
        showcase.yaw_deg = std::sin(visual_clock_ * 0.38F) * 26.0F;
        showcase.distance = 31.0F;
        showcase.fov_deg = 43.0F;
        showcase.follow_weight = 0.0F;
        showcase.near_z = 2.0F;
        showcase.far_z = 200.0F;
        camera_rig_.set_anchor_focus(focus);
        camera_rig_.set_target_preset(showcase);
        if (snap_camera_next_) {
            camera_rig_.snap_to_target();
            snap_camera_next_ = false;
        } else {
            camera_rig_.update(clamped_dt, nullptr);
            camera_rig_.capture_previous();
        }
        camera_fixed_stepped_ = false;
    } else if (paused) {
        // Keep camera focus anchored at the frozen pause position while still allowing F preset transitions.
        if (snap_camera_next_) {
            snap_camera_to_state(registry, track, state, local_car);
        } else {
            const wope::Vec3 frozen_focus = camera_rig_.current_focus();
            camera_rig_.set_anchor_focus(frozen_focus);
            camera_rig_.set_target_preset(camera_preset_params(preset_, zoom_));
            camera_rig_.update(clamped_dt, &frozen_focus);
            camera_rig_.capture_previous();
        }
        camera_fixed_stepped_ = false;
    } else if (non_stepping_results) {
        if (local_car != entt::null && registry.valid(local_car) &&
            registry.all_of<wope::components::TransformComponent, f1_racer::CarPhysicsComponent>(
                local_car)) {
            if (snap_camera_next_) {
                snap_camera_to_state(registry, track, state, local_car);
            } else {
                const auto& tf =
                    registry.get<const wope::components::TransformComponent>(local_car);
                const wope::Vec2 local_sim{tf.position.x, tf.position.y};
                const wope::Vec3 focus =
                    sim_to_world_pos(local_sim, smooth_focus_y_) + smooth_look_ahead_;
                camera_rig_.set_anchor_focus(focus);
                camera_rig_.set_target_preset(camera_preset_params(preset_, zoom_));
                camera_rig_.update(clamped_dt, &focus);
                camera_rig_.capture_previous();
            }
        }
        camera_fixed_stepped_ = false;
    } else if (snap_camera_next_) {
        snap_camera_to_state(registry, track, state, local_car);
    }
}

void F1Racer3DRenderer::update(wope::f32 dt, entt::registry& registry,
                               const f1_racer::TrackData& track,
                               f1_racer::RaceStateComponent& state, entt::entity local_car) {
    fixed_update(dt, registry, track, state, local_car);
    update_visuals(dt, registry, track, state, local_car);
}

void F1Racer3DRenderer::update_dynamic_point_lights(const entt::registry& registry,
                                                    const f1_racer::TrackData& track,
                                                    wope::Vec3 cam_focus, wope::f32 cull_dist_sq,
                                                    wope::f32 alpha) {
    rasterizer_.clear_point_lights();

    // Priority 1: Active FuelDrum blast flashes.
    for (const auto& inst : destructible_anims_) {
        if (inst.flash_timer <= 0.0F || dist_sq_xz(inst.origin, cam_focus) > cull_dist_sq) {
            continue;
        }
        const wope::f32 t = std::clamp(inst.flash_timer / 0.40F, 0.0F, 1.0F);
        if (!rasterizer_.add_point_light(wope::PointLight3D{
                .position = inst.origin + wope::Vec3{0.0F, 1.15F, 0.0F},
                .color = {255U, 192U, 72U, 255U},
                .radius = 9.5F,
                .intensity = 1.45F * t,
            })) {
            return;
        }
    }

    // Priority 2: Cars (wreck fires, ERS/backfire exhaust plumes, hard braking glow).
    auto car_view = registry.view<const wope::components::TransformComponent,
                                  const f1_racer::CarIdentityComponent,
                                  const f1_racer::CarPhysicsComponent>();
    for (auto e : car_view) {
        const auto& id = car_view.get<const f1_racer::CarIdentityComponent>(e);
        const auto& phys = car_view.get<const f1_racer::CarPhysicsComponent>(e);
        const wope::usize ci = static_cast<wope::usize>(id.car_index % f1_racer::kCarCount);
        const auto& anim = car_anims_[ci];

        const CarVisualPose3D pose = interpolated_car_pose(e, registry, track, alpha);
        const wope::Vec3 wpos = sim_to_world_pos(pose.pos, pose.base_y);
        if (dist_sq_xz(wpos, cam_focus) > cull_dist_sq) {
            continue;
        }
        const wope::Vec2 fwd = wope::angle_to_vec2(pose.heading);
        const wope::Vec3 rear_w{wpos.x - fwd.x * 1.45F, wpos.y + 0.55F, wpos.z - fwd.y * 1.45F};

        if (phys.destroyed) {
            const wope::f32 flicker =
                0.78F + 0.22F * std::sin(visual_clock_ * 24.0F + static_cast<wope::f32>(ci) * 2.1F);
            const wope::f32 boost = (phys.explosion_timer > 0.0F) ? 1.45F : 0.72F;
            if (!rasterizer_.add_point_light(wope::PointLight3D{
                    .position = wpos + wope::Vec3{0.0F, 1.10F, 0.0F},
                    .color = {255U, 128U, 36U, 255U},
                    .radius = (phys.explosion_timer > 0.0F) ? 9.5F : 5.5F,
                    .intensity = boost * flicker,
                })) {
                return;
            }
        } else if (phys.ers_active || anim.backfire_timer > 0.0F) {
            const bool pure_backfire = !phys.ers_active;
            if (!rasterizer_.add_point_light(wope::PointLight3D{
                    .position = rear_w,
                    .color = pure_backfire ? wope::Color{255U, 176U, 58U, 255U}
                                           : wope::Color{82U, 226U, 255U, 255U},
                    .radius = pure_backfire ? 5.2F : 6.8F,
                    .intensity = pure_backfire ? 0.85F : 0.95F,
                })) {
                return;
            }
        } else if (anim.brake_heat > 0.35F) {
            if (!rasterizer_.add_point_light(wope::PointLight3D{
                    .position = rear_w,
                    .color = {255U, 64U, 36U, 255U},
                    .radius = 4.6F,
                    .intensity = 0.65F * anim.brake_heat,
                })) {
                return;
            }
        }
    }

    // Priority 3: Animated landmarks (Volcano lava vents & Islands rotating lighthouse beacon).
    if (scene_.theme == f1_racer::TrackTheme::Volcano ||
        scene_.theme == f1_racer::TrackTheme::Islands) {
        for (const auto& inst : scene_.props) {
            if (inst.kind != f1_racer::kPropScenic ||
                dist_sq_xz(inst.world_pos, cam_focus) > cull_dist_sq) {
                continue;
            }
            const wope::f32 sc =
                std::clamp(std::max(inst.half_extents_xz.x, inst.half_extents_xz.y) * 0.92F, 0.75F,
                           1.65F);
            if (scene_.theme == f1_racer::TrackTheme::Volcano) {
                const wope::f32 pulse =
                    0.75F + 0.30F * std::sin(visual_clock_ * 4.2F + inst.world_pos.x * 0.3F);
                if (!rasterizer_.add_point_light(wope::PointLight3D{
                        .position = inst.world_pos + wope::Vec3{0.0F, 1.35F * sc, 0.0F},
                        .color = {255U, 108U, 28U, 255U},
                        .radius = 8.5F,
                        .intensity = 0.88F * pulse,
                    })) {
                    return;
                }
            } else {
                const wope::f32 rot = visual_clock_ * 1.45F + inst.yaw;
                const wope::Vec3 beam_lit =
                    inst.world_pos + wope::Vec3{std::cos(rot) * 3.2F * sc, 3.48F * 1.25F * sc,
                                                -std::sin(rot) * 3.2F * sc};
                if (!rasterizer_.add_point_light(wope::PointLight3D{
                        .position = beam_lit,
                        .color = {255U, 236U, 138U, 255U},
                        .radius = 10.5F * sc,
                        .intensity = 0.85F,
                    })) {
                    return;
                }
            }
        }
    }
}

void F1Racer3DRenderer::render_props(wope::Vec3 cam_focus, wope::f32 cull_radius,
                                     f1_racer::WeatherType weather) {
    const f1_racer::TrackTheme theme = scene_.theme;

    const std::array<std::pair<wope::Color, bool>, 5> planet_pal = {{
        {{236U, 178U, 88U, 255U}, true},
        {{76U, 192U, 246U, 255U}, false},
        {{216U, 92U, 158U, 255U}, true},
        {{228U, 102U, 68U, 255U}, false},
        {{96U, 218U, 172U, 255U}, true},
    }};
    const std::array<wope::Color, 4> umbrella_cols = {{
        {238U, 62U, 58U, 255U},
        {42U, 184U, 224U, 255U},
        {248U, 198U, 48U, 255U},
        {238U, 98U, 168U, 255U},
    }};
    const std::array<wope::Color, 4> city_tints = {{
        {236U, 242U, 252U, 255U},
        {214U, 224U, 238U, 255U},
        {194U, 216U, 238U, 255U},
        {240U, 234U, 222U, 255U},
    }};

    const wope::f32 wind_amp =
        (weather == f1_racer::WeatherType::Rain)
            ? 0.082F
            : ((weather == f1_racer::WeatherType::Cloudy) ? 0.056F : 0.036F);
    const wope::f32 wind_freq =
        (weather == f1_racer::WeatherType::Rain) ? 3.2F : 1.9F;

    for (const auto& inst : scene_.props) {
        const wope::f32 d2 = dist_sq_xz(inst.world_pos, cam_focus);
        const wope::f32 max_r = cull_radius + inst.cull_radius;
        if (d2 > max_r * max_r) {
            continue;
        }

        const wope::Mat4 base_tr =
            wope::mat4_translation(inst.world_pos) * wope::mat4_rotation_y(inst.yaw);
        const wope::f32 sx = inst.half_extents_xz.x;
        const wope::f32 sz = inst.half_extents_xz.y;
        const wope::f32 sr = std::max(sx, sz);

        if (inst.kind == f1_racer::kPropGrandstand) {
            const wope::Mat4 gm = base_tr * wope::mat4_scale({sx, 1.15F, sz});
            wope::DrawParams3D sp{};
            sp.model = gm;
            rasterizer_.draw_mesh(assets_.grandstand_structure, sp);
            wope::DrawParams3D tp{};
            tp.model = gm;
            tp.texture = assets_.textures.grandstand.view();
            rasterizer_.draw_mesh(assets_.grandstand_tiers, tp);
        } else if (inst.kind == f1_racer::kPropPitGarage) {
            const wope::Mat4 pm = base_tr * wope::mat4_scale({sx, 1.05F, sz});
            wope::DrawParams3D wp{};
            wp.model = pm;
            wp.texture = assets_.textures.pit_garage.view();
            rasterizer_.draw_mesh(assets_.pit_garage_walls, wp);
            wope::DrawParams3D rp{};
            rp.model = pm;
            rasterizer_.draw_mesh(assets_.pit_garage_roof, rp);
        } else if (inst.kind == f1_racer::kPropBridgePylon) {
            wope::DrawParams3D p{};
            p.model = wope::mat4_translation(inst.world_pos) * wope::mat4_scale({1.0F, 1.0F, 1.0F});
            p.rim_strength = 0.18F;
            rasterizer_.draw_mesh(assets_.bridge_pylon, p);
        } else if (inst.kind == f1_racer::kPropTree) {
            const wope::f32 tree_s = std::clamp(sr * 0.92F, 0.72F, 1.65F);
            rasterizer_.draw_contact_shadow(inst.world_pos, tree_s * 1.45F, tree_s * 1.45F,
                                            {12U, 18U, 14U, 255U}, 6U);
            wope::DrawParams3D p{};
            // Gentle sinusoidal wind sway on trees (desert cacti remain rigid).
            if (theme == f1_racer::TrackTheme::Desert) {
                p.model = base_tr * wope::mat4_scale({tree_s, tree_s, tree_s});
                rasterizer_.draw_mesh(assets_.tree_cactus, p);
            } else {
                const wope::f32 phase =
                    visual_clock_ * wind_freq + inst.world_pos.x * 0.23F + inst.world_pos.z * 0.19F;
                const wope::f32 sway_z = std::sin(phase) * wind_amp;
                const wope::f32 sway_x = std::cos(phase * 0.78F) * (wind_amp * 0.65F);
                p.model = base_tr * wope::mat4_rotation_z(sway_z) * wope::mat4_rotation_x(sway_x) *
                          wope::mat4_scale({tree_s, tree_s, tree_s});
                if (theme == f1_racer::TrackTheme::Beach ||
                    theme == f1_racer::TrackTheme::Islands) {
                    rasterizer_.draw_mesh(assets_.tree_palm, p);
                } else if (theme == f1_racer::TrackTheme::Arctic ||
                           theme == f1_racer::TrackTheme::Mountains) {
                    rasterizer_.draw_mesh(assets_.tree_snow_pine, p);
                } else if (theme == f1_racer::TrackTheme::Forest) {
                    rasterizer_.draw_mesh(assets_.tree_pine, p);
                } else {
                    rasterizer_.draw_mesh(assets_.tree_oak, p);
                }
            }
        } else if (inst.kind == f1_racer::kPropBuilding) {
            if (theme == f1_racer::TrackTheme::City) {
                const wope::f32 h_scale = 0.85F + static_cast<wope::f32>(inst.variant % 4U) * 0.32F;
                const wope::Mat4 cm = base_tr * wope::mat4_scale({sx, h_scale, sz});
                wope::DrawParams3D sp{};
                sp.model = cm;
                sp.texture = assets_.textures.skyscraper.view();
                sp.tint = city_tints[inst.variant % city_tints.size()];
                rasterizer_.draw_mesh(assets_.city_tower_shaft, sp);
                wope::DrawParams3D rp{};
                rp.model = cm;
                rp.tint = city_tints[inst.variant % city_tints.size()];
                rasterizer_.draw_mesh(inst.variant == 0U ? assets_.city_tower_roof_helipad
                                                         : assets_.city_tower_roof_penthouse,
                                      rp);
            } else if (theme == f1_racer::TrackTheme::Village) {
                wope::DrawParams3D p{};
                p.model = base_tr * wope::mat4_scale({sx, 1.0F, sz});
                rasterizer_.draw_mesh(assets_.village_cottage, p);
            } else if (theme == f1_racer::TrackTheme::Beach ||
                       theme == f1_racer::TrackTheme::Islands) {
                const wope::f32 hs = std::clamp(sr, 0.85F, 1.75F);
                rasterizer_.draw_contact_shadow(inst.world_pos, hs * 1.7F, hs * 1.7F,
                                                {24U, 20U, 14U, 255U}, 6U);
                wope::DrawParams3D p{};
                p.model = base_tr * wope::mat4_scale({hs, hs * 0.95F, hs});
                rasterizer_.draw_mesh(assets_.beach_hut, p);
            } else if (theme == f1_racer::TrackTheme::Desert) {
                wope::DrawParams3D p{};
                p.model = base_tr * wope::mat4_scale({sx, 1.05F + (inst.variant % 3U) * 0.25F, sz});
                rasterizer_.draw_mesh(assets_.desert_mesa, p);
            } else if (theme == f1_racer::TrackTheme::Mountains) {
                const wope::f32 ms = std::clamp(sr * 1.05F, 1.1F, 2.3F);
                wope::DrawParams3D p{};
                p.model = base_tr * wope::mat4_scale({ms, ms * 1.15F, ms});
                rasterizer_.draw_mesh(assets_.mountain_peak, p);
            } else if (theme == f1_racer::TrackTheme::Volcano) {
                const wope::f32 vs = std::clamp(sr * 1.05F, 0.95F, 2.0F);
                wope::DrawParams3D p{};
                p.model = base_tr * wope::mat4_scale({vs, vs * 1.15F, vs});
                rasterizer_.draw_mesh(assets_.volcano_spire, p);
            } else if (theme == f1_racer::TrackTheme::Clouds) {
                wope::DrawParams3D p{};
                p.model = base_tr * wope::mat4_scale({sx, 1.05F, sz});
                rasterizer_.draw_mesh(assets_.cloud_puff, p);
            } else if (theme == f1_racer::TrackTheme::Galaxy) {
                const auto [pcol, has_ring] = planet_pal[inst.variant % planet_pal.size()];
                const wope::f32 ps = std::clamp(sr * 0.90F, 0.95F, 1.9F);
                const wope::f32 bob_y =
                    std::sin(visual_clock_ * 1.2F + inst.world_pos.x * 0.2F) * 0.25F;
                const wope::Mat4 pm =
                    wope::mat4_translation(inst.world_pos + wope::Vec3{0.0F, bob_y, 0.0F}) *
                    wope::mat4_rotation_y(visual_clock_ * 0.35F + inst.yaw) *
                    wope::mat4_scale({ps, ps, ps});
                wope::DrawParams3D pb{};
                pb.model = pm;
                pb.tint = pcol;
                pb.specular_strength = 0.22F;
                pb.rim_strength = 0.32F;
                pb.rim_color = {184U, 212U, 255U, 255U};
                rasterizer_.draw_mesh(assets_.planet_body, pb);
                if (has_ring) {
                    wope::DrawParams3D pr{};
                    pr.model = pm;
                    pr.double_sided = true;
                    pr.unlit = true;
                    rasterizer_.draw_mesh(assets_.planet_ring, pr);
                }
            }
        } else if (inst.kind == f1_racer::kPropScenic) {
            const wope::f32 sc = std::clamp(sr * 0.92F, 0.75F, 1.65F);
            wope::DrawParams3D p{};
            p.model = base_tr * wope::mat4_scale({sc, sc, sc});
            if (theme == f1_racer::TrackTheme::Beach) {
                const wope::f32 canopy_sway =
                    std::sin(visual_clock_ * wind_freq + inst.world_pos.x * 0.3F) * (wind_amp * 0.55F);
                p.model = base_tr * wope::mat4_rotation_z(canopy_sway) *
                          wope::mat4_scale({sc, sc, sc});
                p.tint = umbrella_cols[inst.variant % umbrella_cols.size()];
                rasterizer_.draw_mesh(assets_.beach_umbrella, p);
            } else if (theme == f1_racer::TrackTheme::Village) {
                rasterizer_.draw_mesh(assets_.windmill_tower, p);
                // Spinning 3D windmill sails!
                wope::DrawParams3D ps{};
                ps.model = base_tr * wope::mat4_translation({0.0F, 2.25F * sc, 0.62F * sc}) *
                           wope::mat4_rotation_z(visual_clock_ * 1.8F + inst.yaw) *
                           wope::mat4_scale({sc, sc, sc});
                rasterizer_.draw_mesh(assets_.windmill_sails, ps);
            } else if (theme == f1_racer::TrackTheme::Islands) {
                const wope::Mat4 lm = wope::mat4_translation(inst.world_pos) *
                                      wope::mat4_scale({sc * 1.15F, sc * 1.25F, sc * 1.15F});
                p.model = lm;
                p.rim_strength = 0.22F;
                rasterizer_.draw_mesh(assets_.lighthouse, p);

                // Emissive golden lantern glass + sweeping rotating Bayer-dithered light cone!
                wope::DrawParams3D lp{};
                lp.model = lm;
                lp.emissive = 1.0F;
                rasterizer_.draw_mesh(assets_.lighthouse_lamp, lp);

                const wope::f32 beam_yaw = visual_clock_ * 1.45F + inst.yaw;
                wope::DrawParams3D bp{};
                bp.model = wope::mat4_translation(inst.world_pos +
                                                  wope::Vec3{0.0F, 3.48F * sc * 1.25F, 0.0F}) *
                           wope::mat4_rotation_y(beam_yaw) *
                           wope::mat4_scale({sc, sc, sc});
                bp.unlit = true;
                bp.double_sided = true;
                bp.write_depth = false;
                bp.dither_stipple = true;
                bp.dither_level = 6U;
                rasterizer_.draw_mesh(assets_.lighthouse_beam, bp);
            } else if (theme == f1_racer::TrackTheme::Volcano) {
                rasterizer_.draw_mesh(assets_.volcano_vent, p);
                // Pulsing emissive molten magma core atop the volcanic vent!
                const wope::f32 pulse =
                    0.70F + 0.30F * std::sin(visual_clock_ * 4.2F + inst.world_pos.x * 0.3F);
                const wope::f32 lava_bob =
                    0.96F + 0.08F * std::sin(visual_clock_ * 5.6F + inst.world_pos.z * 0.4F);
                wope::DrawParams3D lv{};
                lv.model = base_tr * wope::mat4_scale({sc * lava_bob, sc * lava_bob, sc * lava_bob});
                lv.emissive = 0.65F + 0.35F * pulse;
                rasterizer_.draw_mesh(assets_.volcano_vent_lava, lv);
            } else if (theme == f1_racer::TrackTheme::Clouds) {
                p.rim_strength = 0.24F;
                rasterizer_.draw_mesh(assets_.cloud_temple, p);
            } else if (theme == f1_racer::TrackTheme::Galaxy) {
                p.model = wope::mat4_translation(inst.world_pos) *
                          wope::mat4_rotation_y(visual_clock_ * 0.55F + inst.yaw) *
                          wope::mat4_scale({sc, sc, sc});
                p.rim_strength = 0.25F;
                p.rim_color = {184U, 152U, 255U, 255U};
                rasterizer_.draw_mesh(assets_.asteroid, p);
            } else if (theme == f1_racer::TrackTheme::Park) {
                if (inst.variant == 0U) {
                    rasterizer_.draw_mesh(assets_.park_fountain, p);
                    // Animated pulsing, bobbing & spinning fountain water spray plume!
                    const wope::f32 pulse =
                        0.86F + 0.22F * std::sin(visual_clock_ * 6.8F + inst.world_pos.x * 0.3F);
                    const wope::f32 bob =
                        std::sin(visual_clock_ * 5.2F + inst.world_pos.z * 0.2F) * 0.08F;
                    wope::DrawParams3D sp{};
                    sp.model = base_tr *
                               wope::mat4_translation({0.0F, (1.06F + bob) * sc, 0.0F}) *
                               wope::mat4_rotation_y(visual_clock_ * 2.2F) *
                               wope::mat4_scale({sc, sc * pulse, sc});
                    sp.emissive = 0.28F;
                    rasterizer_.draw_mesh(assets_.park_fountain_spray, sp);
                } else {
                    p.tint = (inst.variant == 1U) ? wope::Color{246U, 96U, 134U, 255U}
                                                  : wope::Color{252U, 218U, 72U, 255U};
                    rasterizer_.draw_mesh(assets_.park_flowerbed, p);
                }
            } else if (theme == f1_racer::TrackTheme::Arctic) {
                rasterizer_.draw_mesh(assets_.igloo, p);
            } else if (theme == f1_racer::TrackTheme::Mountains) {
                p.model = base_tr * wope::mat4_scale({sx, 1.0F, sz});
                rasterizer_.draw_mesh(assets_.alpine_chalet, p);
            } else {
                rasterizer_.draw_mesh(assets_.boulder, p);
            }
        }
    }
}

void F1Racer3DRenderer::render_destructibles(const f1_racer::TrackData& track,
                                             const f1_racer::RaceStateComponent& state,
                                             wope::Vec3 cam_focus, wope::f32 cull_dist_sq) {
    const wope::Color cluster_col = theme_cluster_tint(track.palette.theme);

    auto draw_prop_mesh = [&](wope::u8 kind, wope::DrawParams3D& p) {
        p.rim_strength = 0.22F;
        switch (kind) {
            case f1_racer::kDestructibleCone:
                rasterizer_.draw_mesh(assets_.prop_cone, p);
                break;
            case f1_racer::kDestructibleBollard:
                rasterizer_.draw_mesh(assets_.prop_bollard, p);
                break;
            case f1_racer::kDestructibleCrate:
                rasterizer_.draw_mesh(assets_.prop_crate, p);
                break;
            case f1_racer::kDestructibleThemeCluster:
                p.tint = cluster_col;
                p.unlit = (track.palette.theme == f1_racer::TrackTheme::Galaxy);
                rasterizer_.draw_mesh(assets_.prop_cluster, p);
                break;
            case f1_racer::kDestructibleTireStack:
                rasterizer_.draw_mesh(assets_.prop_tire_stack, p);
                break;
            case f1_racer::kDestructibleSponsorBoard:
                p.rim_strength = 0.28F;
                rasterizer_.draw_mesh(assets_.prop_sponsor_board, p);
                break;
            case f1_racer::kDestructibleFuelDrum:
                p.rim_strength = 0.34F;
                p.rim_color = {255U, 212U, 148U, 255U};
                rasterizer_.draw_mesh(assets_.prop_fuel_drum, p);
                break;
            default:
                rasterizer_.draw_mesh(assets_.prop_cone, p);
                break;
        }
    };

    for (wope::usize i = 0U; i < track.destructibles.size(); ++i) {
        const auto& prop = track.destructibles[i];
        const bool broken =
            (i < state.destructibles_broken.size() && state.destructibles_broken[i] != 0U);
        const wope::f32 prop_y = world_deck_y(track, prop.pos, prop.layer);
        const wope::Vec3 wp = sim_to_world_pos(prop.pos, prop_y);
        if (dist_sq_xz(wp, cam_focus) > cull_dist_sq) {
            continue;
        }

        if (!broken) {
            const wope::f32 shadow_sz =
                (prop.kind == f1_racer::kDestructibleTireStack ||
                 prop.kind == f1_racer::kDestructibleSponsorBoard)
                    ? 0.94F
                    : 0.72F;
            rasterizer_.draw_contact_shadow(wp, shadow_sz, shadow_sz, {10U, 12U, 16U, 255U}, 7U);
            wope::DrawParams3D p{};
            p.model = wope::mat4_translation(wp) *
                      wope::mat4_rotation_y(sim_heading_to_yaw(prop.heading));
            draw_prop_mesh(prop.kind, p);
            continue;
        }

        // Broken prop: animate flying/toppling/tumbling/squashing shatter via DestructionAnimState!
        if (i < destructible_anims_.size()) {
            const auto& inst = destructible_anims_[i];
            if (inst.anim.active && inst.anim.collapse_t < 1.0F) {
                const wope::f32 ct = inst.anim.collapse_t;
                const wope::f32 tilt = inst.anim.tilt_angle();
                const wope::f32 sy = std::max(0.20F, inst.anim.squash_y());
                const wope::Vec3 anim_pos =
                    wp + inst.pos_offset + wope::Vec3{0.0F, std::max(0.0F, inst.anim.offset_y()), 0.0F};

                wope::DrawParams3D p{};
                p.model = wope::mat4_translation(anim_pos) *
                          wope::mat4_rotation_y(inst.anim.fall_yaw() + inst.tumble_rot.y) *
                          wope::mat4_rotation_x(tilt + inst.tumble_rot.x * 0.45F) *
                          wope::mat4_rotation_z(inst.tumble_rot.z * 0.45F) *
                          wope::mat4_scale({1.0F, sy, 1.0F});
                if (ct > 0.62F) {
                    const wope::f32 fade_t = std::clamp((ct - 0.62F) / 0.38F, 0.0F, 1.0F);
                    const wope::u8 dlevel = static_cast<wope::u8>(
                        std::clamp(static_cast<wope::i32>(std::lround((1.0F - fade_t) * 16.0F)),
                                   1, 16));
                    p.dither_stipple = (dlevel < 16U);
                    p.dither_level = dlevel;
                }
                if (inst.flash_timer > 0.18F) {
                    p.emissive = 0.85F;
                }
                draw_prop_mesh(prop.kind, p);
            }
        }
    }
}

void F1Racer3DRenderer::render_spectators(const f1_racer::TrackData& track, wope::Vec3 cam_focus,
                                          wope::f32 cull_dist_sq) {
    for (const auto& sp : track.goal_spectators) {
        const wope::Vec3 wp = sim_to_world_pos(sp.pos, 0.0F);
        if (dist_sq_xz(wp, cam_focus) > cull_dist_sq) {
            continue;
        }
        const wope::f32 hop = std::max(0.0F, std::sin(visual_clock_ * 5.8F + sp.phase)) * 0.14F;
        wope::DrawParams3D bp{};
        bp.model = wope::mat4_translation({wp.x, hop, wp.z});
        bp.tint = sp.shirt_color;
        rasterizer_.draw_mesh(assets_.spectator_body, bp);

        if (sp.has_flag) {
            const wope::f32 wave = std::sin(visual_clock_ * 8.5F + sp.phase) * 0.35F;
            wope::DrawParams3D fp{};
            fp.model = wope::mat4_translation({wp.x, hop, wp.z}) * wope::mat4_rotation_z(wave);
            fp.tint = sp.accent_color;
            rasterizer_.draw_mesh(assets_.spectator_flag, fp);
        }
    }
}

void F1Racer3DRenderer::render_cars(const entt::registry& registry,
                                    const f1_racer::TrackData& track,
                                    const f1_racer::RaceStateComponent& state, wope::f32 alpha) {
    auto view = registry.view<const wope::components::TransformComponent,
                              const f1_racer::CarIdentityComponent,
                              const f1_racer::CarPhysicsComponent>();

    const std::array<wope::Vec3, 4> wheel_offsets = {{
        {0.76F, 0.25F, -0.66F},
        {0.76F, 0.25F, 0.66F},
        {-0.76F, 0.28F, -0.69F},
        {-0.76F, 0.28F, 0.69F},
    }};

    for (auto e : view) {
        const auto& id = view.get<const f1_racer::CarIdentityComponent>(e);
        const auto& phys = view.get<const f1_racer::CarPhysicsComponent>(e);
        const wope::usize ci = static_cast<wope::usize>(id.car_index % f1_racer::kCarCount);
        const wope::usize livery = static_cast<wope::usize>(id.livery_index % f1_racer::kCarCount);
        const auto& anim = car_anims_[ci];

        const CarVisualPose3D pose = interpolated_car_pose(e, registry, track, alpha);
        const wope::Vec2 pos_sim = pose.pos;
        const wope::f32 pitch = pose.pitch;
        const wope::f32 base_y = pose.base_y;
        const wope::Vec3 world_pos = sim_to_world_pos(pos_sim, base_y);
        const wope::f32 yaw = sim_heading_to_yaw(pose.heading);
        const wope::Mat4 base_car_tr =
            wope::mat4_translation(world_pos) * wope::mat4_rotation_y(yaw) *
            wope::mat4_rotation_z(pitch);

        // Grounded contact shadow (continuously tightened on sloped ramps so edges never poke through).
        const wope::f32 pitch_t = std::clamp((std::abs(pitch) - 0.015F) / 0.12F, 0.0F, 1.0F);
        const wope::f32 shadow_rx = 2.35F + (1.45F - 2.35F) * pitch_t;
        rasterizer_.draw_contact_shadow(world_pos, shadow_rx, 1.55F, {8U, 10U, 16U, 255U}, 9U,
                                        0.035F);

        const auto& mesh_parts = assets_.cars[livery];
        if (phys.destroyed) {
            wope::DrawParams3D wp{};
            wp.model = base_car_tr;
            wp.rim_strength = 0.24F;
            wp.rim_color = {255U, 148U, 64U, 255U};
            rasterizer_.draw_mesh(mesh_parts.wreck, wp);

            if (phys.explosion_timer > 0.0F) {
                const wope::f32 progress =
                    1.0F - std::clamp(phys.explosion_timer / f1_racer::kExplosionDuration, 0.0F, 1.0F);
                const wope::f32 radius = (progress < 0.22F)
                                             ? (0.45F + (progress / 0.22F) * 1.45F)
                                             : (1.90F * (1.0F - (progress - 0.22F) / 0.78F));
                if (radius > 0.12F) {
                    const wope::Mat4 fm =
                        wope::mat4_translation(world_pos + wope::Vec3{0.0F, 0.55F + progress * 0.6F, 0.0F}) *
                        wope::mat4_rotation_y(visual_clock_ * 4.5F) *
                        wope::mat4_scale({radius, radius * 0.95F, radius});
                    wope::DrawParams3D fo{};
                    fo.model = fm;
                    fo.unlit = true;
                    fo.dither_stipple = progress > 0.55F;
                    fo.dither_level = 9U;
                    rasterizer_.draw_mesh(assets_.fireball_outer, fo);

                    if (progress < 0.50F) {
                        wope::DrawParams3D fc{};
                        fc.model = fm;
                        fc.unlit = true;
                        rasterizer_.draw_mesh(assets_.fireball_core, fc);
                    }
                }
            }
            continue;
        }

        // Compose sprung chassis transform: Spring1D heave, collision yaw wobble, braking/squat pitch & cornering roll!
        const wope::f32 susp_heave = std::clamp(anim.heave_spring.value, -0.08F, 0.14F);
        const wope::f32 susp_pitch = std::clamp(anim.pitch_spring.value, -0.15F, 0.14F);
        const wope::f32 susp_roll = std::clamp(anim.roll_spring.value, -0.20F, 0.20F);
        const wope::f32 susp_yaw = std::clamp(anim.yaw_wobble.value, -0.18F, 0.18F);

        const wope::Mat4 body_tr =
            base_car_tr * wope::mat4_translation({0.0F, susp_heave, 0.0F}) *
            wope::mat4_rotation_y(susp_yaw) * wope::mat4_rotation_z(susp_pitch) *
            wope::mat4_rotation_x(susp_roll);

        const bool boosted_rim = (phys.ers_active || phys.slipstream_factor > 0.10F);
        const wope::f32 car_rim = boosted_rim ? 0.46F : 0.28F;
        const wope::Color car_rim_col =
            boosted_rim ? wope::Color{116U, 238U, 255U, 255U}
                        : wope::Color{242U, 248U, 255U, 255U};

        // 1. Sculpted F1 chassis with metallic sheen & crisp Fresnel rim highlight.
        wope::DrawParams3D cp{};
        cp.model = body_tr;
        cp.specular_strength = 0.32F;
        cp.shininess = 24.0F;
        cp.rim_strength = car_rim;
        cp.rim_color = car_rim_col;
        rasterizer_.draw_mesh(mesh_parts.chassis, cp);

        // 2. Articulated DRS rear wing flap (pivots smoothly open on straights/ERS/slipstream, snaps shut under braking!).
        {
            const wope::f32 flap_angle = drs_flap_angle_rad(anim.drs_spring.value);
            wope::DrawParams3D fp{};
            fp.model = body_tr * wope::mat4_translation({-1.18F, 0.63F, 0.0F}) *
                       wope::mat4_rotation_z(flap_angle);
            fp.specular_strength = 0.30F;
            fp.shininess = 24.0F;
            fp.rim_strength = car_rim;
            fp.rim_color = car_rim_col;
            rasterizer_.draw_mesh(mesh_parts.rear_wing_flap, fp);
        }

        // 3. Articulated driver helmet + visor (turns into corners with steering & leans outward with lateral G!).
        {
            wope::DrawParams3D hp{};
            hp.model = body_tr * wope::mat4_translation({0.02F, 0.55F, 0.0F}) *
                       wope::mat4_rotation_y(anim.helmet_yaw) *
                       wope::mat4_rotation_x(anim.helmet_roll);
            hp.specular_strength = 0.36F;
            hp.shininess = 28.0F;
            hp.rim_strength = car_rim;
            hp.rim_color = car_rim_col;
            rasterizer_.draw_mesh(mesh_parts.driver_helmet, hp);
        }

        // 4. Emissive pulsing rear rain / ERS / braking LED light on rear crash box.
        {
            wope::DrawParams3D lp{};
            lp.model = body_tr * wope::mat4_translation({-1.245F, 0.24F, 0.0F});
            lp.emissive = std::clamp(anim.rear_light_glow, 0.0F, 1.0F);
            lp.tint = (anim.rear_light_glow > 0.6F) ? wope::Color{255U, 72U, 54U, 255U}
                                                    : wope::Color{184U, 34U, 30U, 255U};
            rasterizer_.draw_mesh(mesh_parts.rear_light, lp);
        }

        // 5. 4 rolling/steered 3D wheels with independent kerb/gravel suspension travel + glowing hot brake discs!
        const bool rough_surf = (phys.surface == f1_racer::SurfaceType::Kerb ||
                                 phys.surface == f1_racer::SurfaceType::Gravel ||
                                 phys.surface == f1_racer::SurfaceType::Grass);
        const wope::f32 speed_abs = std::abs(phys.forward_speed);
        const wope::f32 wheel_bump_amp =
            (rough_surf && speed_abs > 16.0F)
                ? ((phys.surface == f1_racer::SurfaceType::Kerb ? 0.048F : 0.038F) *
                   std::clamp(speed_abs / 90.0F, 0.35F, 1.0F))
                : 0.0F;

        for (wope::usize wi = 0U; wi < 4U; ++wi) {
            const bool is_front = (wi < 2U);
            const wope::f32 corner_phase =
                anim.wheel_heave_phase + static_cast<wope::f32>(wi) * 1.45F;
            const wope::f32 wheel_travel_y =
                (wheel_bump_amp > 0.0F) ? std::max(0.0F, std::sin(corner_phase)) * wheel_bump_amp
                                        : 0.0F;

            const wope::Vec3 woff = wheel_offsets[wi] + wope::Vec3{0.0F, wheel_travel_y, 0.0F};
            wope::Mat4 hub_tr = base_car_tr * wope::mat4_translation(woff);
            if (is_front) {
                hub_tr = hub_tr * wope::mat4_rotation_y(-steer_visual_[ci]);
            }

            wope::DrawParams3D wp{};
            wp.model = hub_tr * wope::mat4_rotation_z(-wheel_spin_[ci]);
            wp.rim_strength = 0.14F;
            rasterizer_.draw_mesh(is_front ? mesh_parts.wheel_front : mesh_parts.wheel_rear, wp);

            // Emissive glowing hot brake discs proud of wheel inboard & outboard faces (never Z-occluded by tires).
            if (anim.brake_heat > 0.08F) {
                const wope::f32 heat = std::clamp(anim.brake_heat, 0.0F, 1.0F);
                const wope::f32 face_offset = brake_glow_face_offset(is_front);
                const wope::f32 rotor_scale = 0.85F + 0.25F * heat;
                const wope::Color glow_tint{
                    255U,
                    static_cast<wope::u8>(80U + static_cast<wope::u32>(heat * 145.0F)),
                    static_cast<wope::u8>(18U + static_cast<wope::u32>(heat * 74.0F)),
                    255U,
                };
                for (const wope::f32 side_sign : {-1.0F, 1.0F}) {
                    wope::DrawParams3D bp{};
                    const wope::Mat4 face_rot =
                        (side_sign < 0.0F) ? wope::mat4_rotation_y(wope::kPi) : wope::Mat4{};
                    bp.model = hub_tr *
                               wope::mat4_translation({0.0F, 0.0F, side_sign * face_offset}) *
                               face_rot * wope::mat4_scale({rotor_scale, rotor_scale, 1.0F});
                    bp.emissive = 1.0F;
                    bp.double_sided = true;
                    bp.tint = glow_tint;
                    rasterizer_.draw_mesh(mesh_parts.brake_glow, bp);
                }
            }
        }

        // 6. Dynamic animated ERS / backfire exhaust flame plume pivoted at rear exhaust nozzle.
        if (phys.ers_active || anim.backfire_timer > 0.0F) {
            const wope::f32 osc =
                std::sin(visual_clock_ * 42.0F + static_cast<wope::f32>(ci) * 1.7F);
            const wope::f32 len_scale = phys.ers_active
                                            ? (0.95F + 0.34F * osc)
                                            : (0.45F + 0.65F * (anim.backfire_timer / 0.14F));
            const wope::f32 rad_scale = phys.ers_active ? (0.92F + 0.16F * osc) : 0.82F;
            wope::DrawParams3D ep{};
            ep.model = body_tr * wope::mat4_translation({-1.24F, 0.24F, 0.0F}) *
                       wope::mat4_scale({len_scale, rad_scale, rad_scale});
            ep.unlit = true;
            ep.tint = phys.ers_active ? wope::Color{255U, 255U, 255U, 255U}
                                      : wope::Color{255U, 178U, 72U, 255U};
            rasterizer_.draw_mesh(mesh_parts.ers_flame, ep);
        }

        // 7. Subtle slipstream aerodynamic wind streaks alongside car (tilted along ramp pitch).
        if (phys.slipstream_factor > 0.05F) {
            const wope::Vec2 fwd = wope::angle_to_vec2(pose.heading);
            const wope::Vec2 right{-fwd.y, fwd.x};
            const wope::f32 sp = std::sin(pitch);
            for (wope::f32 side : {-1.0F, 1.0F}) {
                const wope::Vec2 a2 = pos_sim + fwd * 8.0F + right * (side * 6.5F);
                const wope::Vec2 b2 = pos_sim - fwd * 12.0F + right * (side * 6.5F);
                rasterizer_.draw_line_3d(sim_to_world_pos(a2, base_y + 0.44F + sp * 1.0F),
                                         sim_to_world_pos(b2, base_y + 0.44F - sp * 1.5F),
                                         {154U, 236U, 255U, 255U});
            }
        }

        // 8. Optional 3D debug collision box (B / F1).
        if (state.show_debug) {
            const wope::f32 r = phys.collision_radius * kWorldScale;
            rasterizer_.draw_aabb_wireframe(
                {world_pos.x - r, base_y + 0.05F, world_pos.z - r},
                {world_pos.x + r, base_y + 0.90F, world_pos.z + r},
                id.is_player ? kCyan : kGold);
        }
    }
}

void F1Racer3DRenderer::render_birds(const f1_racer::RaceStateComponent& state,
                                     wope::Vec3 cam_focus, wope::f32 cull_dist_sq) {
    const std::array<wope::Color, 3> bird_cols = {{
        {244U, 246U, 252U, 255U},
        {178U, 166U, 152U, 255U},
        {96U, 114U, 142U, 255U},
    }};
    for (const auto& bird : state.birds) {
        const wope::Vec3 ground_p = sim_to_world_pos(bird.pos, 0.0F);
        if (dist_sq_xz(ground_p, cam_focus) > cull_dist_sq) {
            continue;
        }
        const wope::f32 alt_y =
            (bird.state == f1_racer::BirdState::Perched) ? 0.14F : (0.35F + bird.altitude * 0.24F);
        const wope::f32 heading = (bird.state == f1_racer::BirdState::Flying &&
                                   wope::length_sq(bird.vel) > 0.1F)
                                      ? std::atan2(bird.vel.y, bird.vel.x)
                                      : (bird.peck_timer * 0.4F);
        const wope::f32 yaw = sim_heading_to_yaw(heading);
        const wope::Color bcol = bird_cols[bird.tint % bird_cols.size()];

        rasterizer_.draw_contact_shadow(ground_p, 0.34F, 0.34F, {10U, 12U, 16U, 255U}, 5U, 0.035F);

        const wope::Mat4 bm =
            wope::mat4_translation({ground_p.x, alt_y, ground_p.z}) * wope::mat4_rotation_y(yaw);
        wope::DrawParams3D bp{};
        bp.model = bm;
        bp.tint = bcol;
        rasterizer_.draw_mesh(assets_.bird_body, bp);

        const wope::f32 flap = (bird.state == f1_racer::BirdState::Flying)
                                   ? std::sin(bird.flap_phase) * 0.65F
                                   : 0.10F;
        for (wope::f32 side : {-1.0F, 1.0F}) {
            wope::DrawParams3D wp{};
            wp.model = bm * wope::mat4_rotation_x(side * flap) *
                       wope::mat4_scale({1.0F, 1.0F, side});
            wp.tint = bcol;
            wp.double_sided = true;
            rasterizer_.draw_mesh(assets_.bird_wing, wp);
        }
    }
}

void F1Racer3DRenderer::render_gantry_lights(const f1_racer::RaceStateComponent& state) {
    const bool is_countdown = (state.phase == f1_racer::RacePhase::GridCountdown);
    const bool green_go =
        (state.phase == f1_racer::RacePhase::Racing && state.race_clock < 1.6F);

    for (wope::usize i = 0U; i < 5U; ++i) {
        wope::Color lcol{44U, 28U, 30U, 255U};
        bool lit = false;
        if (is_countdown && i < state.lights_lit) {
            lcol = {255U, 36U, 30U, 255U};
            lit = true;
        } else if (green_go) {
            lcol = {66U, 248U, 114U, 255U};
            lit = true;
        }
        wope::DrawParams3D lp{};
        lp.model = wope::mat4_translation(scene_.gantry_lights[i]) *
                   wope::mat4_rotation_y(scene_.gantry_yaw) *
                   wope::mat4_scale({0.26F, 0.34F, 0.34F});
        lp.tint = lcol;
        lp.unlit = lit;
        lp.emissive = lit ? 1.0F : 0.0F;
        rasterizer_.draw_mesh(assets_.unit_cube, lp);
    }
}

void F1Racer3DRenderer::render(const entt::registry& registry, const f1_racer::TrackData& track,
                               const f1_racer::RaceStateComponent& state, entt::entity local_car,
                               wope::f32 alpha) {
    (void)local_car;
    if (!has_scene_) {
        load_circuit(track, state.weather, true);
    }

    const wope::f32 clamped_alpha = std::isfinite(alpha) ? std::clamp(alpha, 0.0F, 1.0F) : 1.0F;
    const bool sim_stepping =
        (state.phase == f1_racer::RacePhase::GridCountdown ||
         state.phase == f1_racer::RacePhase::Racing ||
         state.phase == f1_racer::RacePhase::CheckeredFlag ||
         (state.is_multiplayer && state.phase == f1_racer::RacePhase::Results));
    const bool use_passed_alpha = sim_stepping || (state.phase == f1_racer::RacePhase::Paused);
    const wope::f32 effective_alpha = use_passed_alpha ? clamped_alpha : 1.0F;
    const wope::f32 cam_alpha = (sim_stepping && camera_fixed_stepped_) ? effective_alpha : 1.0F;

    ThemeAtmosphere3D atm = build_theme_atmosphere(scene_.theme, state.weather);
    if (lightning_flash_ > 0.01F) {
        const wope::f32 boost = 1.0F + lightning_flash_ * 1.4F;
        atm.sky_top = scale_color_rgb(atm.sky_top, boost, boost, boost * 1.15F);
        atm.sky_bottom = scale_color_rgb(atm.sky_bottom, boost, boost, boost * 1.15F);
        atm.light.ambient_strength =
            std::min(0.88F, atm.light.ambient_strength + lightning_flash_ * 0.35F);
    }

    rasterizer_.clear_vertical_gradient(atm.sky_top, atm.sky_bottom);
    const wope::Camera3D cam = camera_rig_.build_camera(cam_alpha);
    rasterizer_.set_camera(cam);
    rasterizer_.set_light(atm.light);

    const wope::Vec3 cam_focus = cam.target;
    const wope::f32 base_cull =
        (preset_ == CameraViewPreset3D::DynamicChase) ? 58.0F : 48.0F;
    const wope::f32 cull_radius = base_cull / std::max(0.65F, zoom_);
    const wope::f32 cull_dist_sq = cull_radius * cull_radius;

    // 0. Dynamic PointLight3Ds (fuel blasts, car ERS/braking/wreck fires, volcano vents, lighthouse beacon).
    update_dynamic_point_lights(registry, track, cam_focus, cull_dist_sq, effective_alpha);

    // 1. Textured circuit ground plane.
    {
        wope::DrawParams3D gp{};
        gp.texture = scene_.ground_texture.view();
        gp.depth_bias = 0.0004F;
        gp.unlit = (scene_.theme == f1_racer::TrackTheme::Galaxy);
        rasterizer_.draw_mesh(scene_.ground_mesh, gp);
    }

    // 2. Raised 3D ocean bridges, elevated overpass viaducts & ramps, kerbs, barriers, fences, and gantry.
    if (!scene_.bridge_deck_mesh.empty()) {
        rasterizer_.draw_mesh(scene_.bridge_deck_mesh);
    }
    if (!scene_.bridges_mesh.empty()) {
        wope::DrawParams3D bp{};
        bp.texture = assets_.textures.bridge_rail.view();
        rasterizer_.draw_mesh(scene_.bridges_mesh, bp);
    }
    if (!scene_.overpass_mesh.empty()) {
        wope::DrawParams3D op{};
        op.unlit = (scene_.theme == f1_racer::TrackTheme::Galaxy);
        rasterizer_.draw_mesh(scene_.overpass_mesh, op);
    }
    if (!scene_.overpass_rails_mesh.empty()) {
        wope::DrawParams3D orp{};
        if (scene_.theme == f1_racer::TrackTheme::Galaxy) {
            orp.unlit = true;
        } else if (scene_.theme != f1_racer::TrackTheme::Clouds) {
            orp.texture = assets_.textures.bridge_rail.view();
        }
        rasterizer_.draw_mesh(scene_.overpass_rails_mesh, orp);
    }
    if (!scene_.kerbs_mesh.empty()) {
        rasterizer_.draw_mesh(scene_.kerbs_mesh);
    }
    if (!scene_.barriers_mesh.empty()) {
        wope::DrawParams3D bar_p{};
        if (scene_.theme == f1_racer::TrackTheme::Galaxy) {
            bar_p.unlit = true;
        } else if (scene_.theme != f1_racer::TrackTheme::Volcano) {
            bar_p.texture = assets_.textures.barrier.view();
        }
        rasterizer_.draw_mesh(scene_.barriers_mesh, bar_p);
    }
    if (!scene_.fences_mesh.empty()) {
        rasterizer_.draw_mesh(scene_.fences_mesh);
    }
    if (!scene_.gantry_mesh.empty()) {
        rasterizer_.draw_mesh(scene_.gantry_mesh);
        render_gantry_lights(state);
    }

    // 3. Permanent tire skidmarks & blast/rubber ground decals (no depth write).
    for (const auto& skid : skids_) {
        if (dist_sq_xz(skid.pos, cam_focus) > cull_dist_sq * 0.64F) {
            continue;
        }
        wope::DrawParams3D sp{};
        sp.model = wope::mat4_translation(skid.pos) * wope::mat4_rotation_y(skid.yaw) *
                   wope::mat4_rotation_z(skid.pitch);
        sp.tint = skid.color;
        sp.unlit = true;
        sp.write_depth = false;
        rasterizer_.draw_mesh(assets_.skid_quad, sp);
    }
    decals_.render(rasterizer_, -0.0004F);

    // 4. Static & animated 3D trackside props, destructibles, spectators.
    render_props(cam_focus, cull_radius, state.weather);
    render_destructibles(track, state, cam_focus, cull_dist_sq);
    render_spectators(track, cam_focus, cull_dist_sq);

    // 5. All 6 articulated 3D F1 cars + 3D ambient birds + 3D visual SFX (shockwaves, spark streaks, styled particles).
    render_cars(registry, track, state, effective_alpha);
    render_birds(state, cam_focus, cull_dist_sq);
    shockwaves_.render(rasterizer_, -0.0006F);
    spark_streaks_.render(rasterizer_, -0.002F);
    particles_.render(rasterizer_, 0.70F, 8U);

    // 6. CPU pixel-art post-FX polish (depth silhouettes, speed/impact Bayer vignette, impact/lightning color flash; strict a == 255).
    const wope::f32 outline_thresh =
        (preset_ == CameraViewPreset3D::DynamicChase)
            ? 0.0065F
            : ((preset_ == CameraViewPreset3D::TacticalHigh) ? 0.0038F : 0.0048F);
    const wope::Color outline_col =
        (scene_.theme == f1_racer::TrackTheme::Galaxy)
            ? wope::Color{12U, 10U, 28U, 255U}
            : wope::Color{14U, 16U, 22U, 255U};
    rasterizer_.apply_depth_outline(outline_thresh, outline_col, 0.992F);

    if (speed_vignette_level_ > 0.02F) {
        const wope::Color vig_tint =
            (camera_rig_.trauma() > 0.28F) ? wope::Color{36U, 12U, 14U, 255U}
                                           : wope::Color{10U, 12U, 18U, 255U};
        rasterizer_.apply_bayer_vignette(speed_vignette_level_, vig_tint, 0.62F);
    }

    if (impact_flash_strength_ > 0.04F) {
        rasterizer_.apply_color_flash(impact_flash_tint_, impact_flash_strength_ * 0.42F);
    } else if (lightning_flash_ > 0.25F) {
        rasterizer_.apply_color_flash({216U, 236U, 255U, 255U}, (lightning_flash_ - 0.25F) * 0.35F);
    }
}

}  // namespace f1_racer_3d
