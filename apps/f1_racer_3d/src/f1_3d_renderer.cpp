#include "f1_3d_renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>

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
        snap_all();
        return;
    }

    scene_ = build_circuit_scene_3d(track, weather);
    has_scene_ = true;
    clear_fx();
    prev_broken_.assign(track.destructibles.size(), 0U);
    snap_all();

    if (!track.samples.empty()) {
        const auto s0 = track.sample_at_distance(0.0F);
        camera_rig_.set_anchor_focus(sim_to_world_pos(s0.pos, 0.0F));
        camera_rig_.snap_to_target();
    }
}

void F1Racer3DRenderer::clear_fx() noexcept {
    particles_.clear();
    total_particles_emitted_ = 0ULL;
    skids_.clear();
    skid_write_idx_ = 0U;
    wheel_spin_.fill(0.0F);
    steer_visual_.fill(0.0F);
    last_skid_valid_.fill(false);
    prev_destroyed_.fill(false);
    smooth_look_ahead_ = {0.0F, 0.0F, 0.0F};
    smooth_focus_y_ = 0.25F;
    zoom_ = f1_racer::kSpeedZoomStartZoom;
    camera_rig_.set_target_preset(camera_preset_params(preset_, zoom_));
    camera_rig_.clear_trauma();
    snap_all();
}

void F1Racer3DRenderer::snap_all() noexcept {
    for (auto& p : prev_cars_) {
        p = PrevCarVisualState{};
        p.snap = true;
    }
    curr_visual_y_.fill(0.0F);
    curr_visual_y_pos_.fill({0.0F, 0.0F});
    curr_visual_y_valid_.fill(false);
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

    // Detect newly broken destructible props and spawn crisp 3D splinter bursts at fixed rate.
    if (state.destructibles_broken.size() == track.destructibles.size()) {
        if (prev_broken_.size() != state.destructibles_broken.size()) {
            prev_broken_ = state.destructibles_broken;
        } else if (!paused) {
            for (wope::usize i = 0U; i < state.destructibles_broken.size(); ++i) {
                if (state.destructibles_broken[i] != 0U && prev_broken_[i] == 0U) {
                    const auto& prop = track.destructibles[i];
                    wope::Color ca{252U, 126U, 26U, 255U};
                    wope::Color cb{246U, 248U, 252U, 255U};
                    if (prop.kind == 1U) {
                        ca = {226U, 44U, 38U, 255U};
                    } else if (prop.kind == 2U) {
                        ca = {174U, 122U, 66U, 255U};
                        cb = {126U, 86U, 44U, 255U};
                    } else if (prop.kind == 3U) {
                        ca = theme_cluster_tint(track.palette.theme);
                        cb = {246U, 248U, 252U, 255U};
                    }
                    const wope::f32 prop_y = world_deck_y(track, prop.pos, prop.layer);
                    particles_.emit_burst(wope::fx::ParticleBurstParams3D{
                        .origin = sim_to_world_pos(prop.pos, prop_y + 0.35F),
                        .color_a = ca,
                        .color_b = cb,
                        .count = 10U,
                        .speed = 5.5F,
                        .size = 0.22F,
                        .min_life = 0.35F,
                        .max_life = 0.72F,
                        .gravity = 16.0F,
                        .spread_xz = 0.30F,
                        .spread_y = 0.25F,
                        .unlit = (track.palette.theme == f1_racer::TrackTheme::Galaxy),
                    });
                    total_particles_emitted_ += 10ULL;
                }
                prev_broken_[i] = state.destructibles_broken[i];
            }
        }
    }

    // Per-car fixed-tick elevation cache & FPS-invariant skidmark / exhaust / dust / explosion emission.
    const bool is_rain = (state.weather == f1_racer::WeatherType::Rain);
    auto car_view = registry.view<const wope::components::TransformComponent,
                                  const f1_racer::CarIdentityComponent,
                                  const f1_racer::CarPhysicsComponent>();
    for (auto e : car_view) {
        const auto& tf = car_view.get<const wope::components::TransformComponent>(e);
        const auto& id = car_view.get<const f1_racer::CarIdentityComponent>(e);
        const auto& phys = car_view.get<const f1_racer::CarPhysicsComponent>(e);
        const wope::usize ci = static_cast<wope::usize>(id.car_index % f1_racer::kCarCount);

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
                });
                ++total_particles_emitted_;
            }

            const wope::f32 hp_ratio =
                phys.max_health > 0.0F ? (phys.health / phys.max_health) : 1.0F;
            if (hp_ratio < 0.45F && (fx_rng_.next_u32() & 3U) == 0U) {
                const bool crit = hp_ratio < 0.25F;
                particles_.emit(wope::fx::Particle3D{
                    .pos = sim_to_world_pos(pos_sim, base_y + 0.45F),
                    .vel = {-fwd.x * 1.5F + (fx_rng_.next_unit_f32() - 0.5F) * 1.2F,
                            2.4F + fx_rng_.next_unit_f32() * 1.4F,
                            -fwd.y * 1.5F + (fx_rng_.next_unit_f32() - 0.5F) * 1.2F},
                    .color = crit ? wope::Color{56U, 58U, 66U, 255U}
                                  : wope::Color{148U, 154U, 164U, 255U},
                    .size = crit ? 0.30F : 0.22F,
                    .life = 0.0F,
                    .max_life = 0.58F,
                    .gravity = -1.2F,
                    .unlit = false,
                });
                ++total_particles_emitted_;
            }
        } else {
            // Destroyed car: massive 3D debris burst on transition + smoldering smoke.
            if (!prev_destroyed_[ci]) {
                prev_destroyed_[ci] = true;
                particles_.emit_burst(wope::fx::ParticleBurstParams3D{
                    .origin = sim_to_world_pos(pos_sim, base_y + 0.45F),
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
                if (e == local_car) {
                    camera_rig_.add_trauma(0.85F);
                }
            } else if ((fx_rng_.next_u32() & 3U) == 0U) {
                particles_.emit(wope::fx::Particle3D{
                    .pos = sim_to_world_pos(pos_sim, base_y + 0.42F),
                    .vel = {(fx_rng_.next_unit_f32() - 0.5F) * 1.4F,
                            2.6F + fx_rng_.next_unit_f32() * 1.4F,
                            (fx_rng_.next_unit_f32() - 0.5F) * 1.4F},
                    .color = (fx_rng_.next_u32() & 7U) == 0U ? wope::Color{252U, 134U, 28U, 255U}
                                                             : wope::Color{44U, 46U, 54U, 255U},
                    .size = 0.30F,
                    .life = 0.0F,
                    .max_life = 0.72F,
                    .gravity = -1.4F,
                    .unlit = false,
                });
                ++total_particles_emitted_;
            }
        }
    }

    // Phase-locked fixed-tick camera tracking during active gameplay (zero car-vs-camera beat jitter).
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
        update_birds(clamped_dt, registry, track, state);

        // Smooth render-rate wheel spin & exponential visual steering.
        const wope::f32 steer_blend = wope::exp_decay_factor(14.0F, clamped_dt);
        auto car_view = registry.view<const f1_racer::CarIdentityComponent,
                                      const f1_racer::CarInputComponent,
                                      const f1_racer::CarPhysicsComponent>();
        for (auto e : car_view) {
            const auto& id = car_view.get<const f1_racer::CarIdentityComponent>(e);
            const auto& in = car_view.get<const f1_racer::CarInputComponent>(e);
            const auto& phys = car_view.get<const f1_racer::CarPhysicsComponent>(e);
            const wope::usize ci = static_cast<wope::usize>(id.car_index % f1_racer::kCarCount);
            if (!phys.destroyed) {
                wheel_spin_[ci] =
                    std::fmod(wheel_spin_[ci] + phys.forward_speed * clamped_dt * 0.22F, kTwoPi);
                const wope::f32 target_steer = std::clamp(in.steer, -1.0F, 1.0F) * 0.38F;
                steer_visual_[ci] += (target_steer - steer_visual_[ci]) * steer_blend;
            }
        }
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

void F1Racer3DRenderer::render_props(wope::Vec3 cam_focus, wope::f32 cull_radius) {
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
            rasterizer_.draw_mesh(assets_.bridge_pylon, p);
        } else if (inst.kind == f1_racer::kPropTree) {
            const wope::f32 tree_s = std::clamp(sr * 0.92F, 0.72F, 1.65F);
            rasterizer_.draw_contact_shadow(inst.world_pos, tree_s * 1.45F, tree_s * 1.45F,
                                            {12U, 18U, 14U, 255U}, 6U);
            wope::DrawParams3D p{};
            p.model = base_tr * wope::mat4_scale({tree_s, tree_s, tree_s});
            if (theme == f1_racer::TrackTheme::Beach || theme == f1_racer::TrackTheme::Islands) {
                rasterizer_.draw_mesh(assets_.tree_palm, p);
            } else if (theme == f1_racer::TrackTheme::Desert) {
                rasterizer_.draw_mesh(assets_.tree_cactus, p);
            } else if (theme == f1_racer::TrackTheme::Arctic ||
                       theme == f1_racer::TrackTheme::Mountains) {
                rasterizer_.draw_mesh(assets_.tree_snow_pine, p);
            } else if (theme == f1_racer::TrackTheme::Forest) {
                rasterizer_.draw_mesh(assets_.tree_pine, p);
            } else {
                rasterizer_.draw_mesh(assets_.tree_oak, p);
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
                const wope::f32 bob_y = std::sin(visual_clock_ * 1.2F + inst.world_pos.x * 0.2F) * 0.25F;
                const wope::Mat4 pm = wope::mat4_translation(inst.world_pos + wope::Vec3{0.0F, bob_y, 0.0F}) *
                                      wope::mat4_rotation_y(visual_clock_ * 0.35F + inst.yaw) *
                                      wope::mat4_scale({ps, ps, ps});
                wope::DrawParams3D pb{};
                pb.model = pm;
                pb.tint = pcol;
                pb.specular_strength = 0.20F;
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
                p.model = wope::mat4_translation(inst.world_pos) *
                          wope::mat4_scale({sc * 1.15F, sc * 1.25F, sc * 1.15F});
                rasterizer_.draw_mesh(assets_.lighthouse, p);
            } else if (theme == f1_racer::TrackTheme::Volcano) {
                p.unlit = false;
                rasterizer_.draw_mesh(assets_.volcano_vent, p);
            } else if (theme == f1_racer::TrackTheme::Clouds) {
                rasterizer_.draw_mesh(assets_.cloud_temple, p);
            } else if (theme == f1_racer::TrackTheme::Galaxy) {
                p.model = wope::mat4_translation(inst.world_pos) *
                          wope::mat4_rotation_y(visual_clock_ * 0.55F + inst.yaw) *
                          wope::mat4_scale({sc, sc, sc});
                rasterizer_.draw_mesh(assets_.asteroid, p);
            } else if (theme == f1_racer::TrackTheme::Park) {
                if (inst.variant == 0U) {
                    rasterizer_.draw_mesh(assets_.park_fountain, p);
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
    for (wope::usize i = 0U; i < track.destructibles.size(); ++i) {
        if (i < state.destructibles_broken.size() && state.destructibles_broken[i] != 0U) {
            continue;
        }
        const auto& prop = track.destructibles[i];
        const wope::f32 prop_y = world_deck_y(track, prop.pos, prop.layer);
        const wope::Vec3 wp = sim_to_world_pos(prop.pos, prop_y);
        if (dist_sq_xz(wp, cam_focus) > cull_dist_sq) {
            continue;
        }
        rasterizer_.draw_contact_shadow(wp, 0.72F, 0.72F, {10U, 12U, 16U, 255U}, 7U);
        wope::DrawParams3D p{};
        p.model = wope::mat4_translation(wp) * wope::mat4_rotation_y(sim_heading_to_yaw(prop.heading));
        if (prop.kind == 0U) {
            rasterizer_.draw_mesh(assets_.prop_cone, p);
        } else if (prop.kind == 1U) {
            rasterizer_.draw_mesh(assets_.prop_bollard, p);
        } else if (prop.kind == 2U) {
            rasterizer_.draw_mesh(assets_.prop_crate, p);
        } else {
            p.tint = cluster_col;
            p.unlit = (track.palette.theme == f1_racer::TrackTheme::Galaxy);
            rasterizer_.draw_mesh(assets_.prop_cluster, p);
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

        const CarVisualPose3D pose = interpolated_car_pose(e, registry, track, alpha);
        const wope::Vec2 pos_sim = pose.pos;
        const wope::f32 pitch = pose.pitch;
        const wope::f32 base_y = pose.base_y;
        const wope::Vec3 world_pos = sim_to_world_pos(pos_sim, base_y);
        const wope::f32 yaw = sim_heading_to_yaw(pose.heading);
        const wope::Mat4 car_tr = wope::mat4_translation(world_pos) * wope::mat4_rotation_y(yaw) *
                                  wope::mat4_rotation_z(pitch);

        // Grounded contact shadow (continuously tightened on sloped ramps so edges never poke through).
        const wope::f32 pitch_t = std::clamp((std::abs(pitch) - 0.015F) / 0.12F, 0.0F, 1.0F);
        const wope::f32 shadow_rx = 2.35F + (1.45F - 2.35F) * pitch_t;
        rasterizer_.draw_contact_shadow(world_pos, shadow_rx, 1.55F, {8U, 10U, 16U, 255U}, 9U,
                                        0.035F);

        const auto& mesh_parts = assets_.cars[livery];
        if (phys.destroyed) {
            wope::DrawParams3D wp{};
            wp.model = car_tr;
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

        // Main sculpted F1 chassis with metallic sheen.
        wope::DrawParams3D cp{};
        cp.model = car_tr;
        cp.specular_strength = 0.30F;
        cp.shininess = 24.0F;
        rasterizer_.draw_mesh(mesh_parts.chassis, cp);

        // 4 spinning 3D wheels (front pair steered by visual steering angle).
        for (wope::usize wi = 0U; wi < 4U; ++wi) {
            const bool is_front = (wi < 2U);
            wope::Mat4 wm = car_tr * wope::mat4_translation(wheel_offsets[wi]);
            if (is_front) {
                wm = wm * wope::mat4_rotation_y(-steer_visual_[ci]);
            }
            wm = wm * wope::mat4_rotation_z(-wheel_spin_[ci]);
            wope::DrawParams3D wp{};
            wp.model = wm;
            rasterizer_.draw_mesh(is_front ? mesh_parts.wheel_front : mesh_parts.wheel_rear, wp);
        }

        // Unlit ERS boost exhaust plume.
        if (phys.ers_active) {
            const wope::f32 pulse = 0.85F + 0.30F * std::sin(visual_clock_ * 38.0F + static_cast<wope::f32>(ci));
            wope::DrawParams3D ep{};
            ep.model = car_tr * wope::mat4_scale({pulse, 1.0F, 1.0F});
            ep.unlit = true;
            rasterizer_.draw_mesh(mesh_parts.ers_flame, ep);
        }

        // Subtle slipstream aerodynamic wind streaks alongside car (tilted along ramp pitch).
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

        // Optional 3D debug collision box (B / F1).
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
        atm.light.ambient_strength = std::min(0.88F, atm.light.ambient_strength + lightning_flash_ * 0.35F);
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

    // 3. Permanent tire skidmarks (distance-culled, ramp-pitched, no depth write).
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

    // 4. Static 3D trackside props, destructibles, spectators.
    render_props(cam_focus, cull_radius);
    render_destructibles(track, state, cam_focus, cull_dist_sq);
    render_spectators(track, cam_focus, cull_dist_sq);

    // 5. All 6 multi-part 3D F1 cars + 3D ambient birds + 3D particle FX.
    render_cars(registry, track, state, effective_alpha);
    render_birds(state, cam_focus, cull_dist_sq);
    particles_.render(rasterizer_, assets_.unit_cube, 0.70F, 8U);
}

}  // namespace f1_racer_3d
