#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <vector>

#include "f1_art.hpp"
#include "f1_components.hpp"
#include "f1_simulation.hpp"
#include "f1_systems.hpp"
#include "f1_tracks.hpp"
#include "f1_types.hpp"
#include "wope/wope.hpp"

namespace {

struct LapEventRecorder {
    std::vector<f1_racer::LapCompletedEvent> laps{};
    std::vector<f1_racer::RaceFinishedEvent> finishes{};

    void on_lap(const f1_racer::LapCompletedEvent& ev) { laps.push_back(ev); }
    void on_finish(const f1_racer::RaceFinishedEvent& ev) { finishes.push_back(ev); }
};

void spawn_cars(wope::ecs::World& world, const f1_racer::TrackData& track, bool all_ai,
                std::array<entt::entity, f1_racer::kCarCount>& out_cars) {
    auto& reg = world.registry();
    const auto& roster = f1_racer::get_driver_roster();
    for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
        const auto& slot = track.grid_slots[i];
        const auto& profile = roster[i];
        const auto car = world.create_entity();
        out_cars[i] = car;
        reg.emplace<wope::components::TransformComponent>(
            car, wope::components::TransformComponent{.position = {slot.pos.x, slot.pos.y, 0.0F}});
        reg.emplace<f1_racer::CarIdentityComponent>(
            car, f1_racer::CarIdentityComponent{
                     .car_index = i,
                     .livery_index = profile.livery_index,
                     .is_player = profile.is_player,
                 });
        reg.emplace<f1_racer::CarInputComponent>(car);
        reg.emplace<f1_racer::CarPhysicsComponent>(
            car, f1_racer::CarPhysicsComponent{.heading = slot.heading, .layer = slot.layer});
        reg.emplace<f1_racer::AIControllerComponent>(
            car, f1_racer::AIControllerComponent{
                     .pace = profile.ai_pace,
                     .aggression = profile.ai_aggression,
                     .preferred_lane = profile.preferred_lane,
                     .lap_pace_variance = 1.0F,
                     .autopilot_enabled = all_ai,
                 });
        reg.emplace<f1_racer::RacerTimingComponent>(
            car, f1_racer::RacerTimingComponent{
                     .prev_spline_s = slot.spline_s,
                     .curr_spline_s = slot.spline_s,
                     .position = i + 1U,
                 });
    }
}

int test_time_formatting() {
    if (f1_racer::format_lap_time(0.0F) != "--:--.--") {
        return 10;
    }
    if (f1_racer::format_lap_time(-2.5F) != "--:--.--") {
        return 11;
    }
    if (f1_racer::format_lap_time(16.42F) != "0:16.42") {
        return 12;
    }
    if (f1_racer::format_lap_time(65.03F) != "1:05.03") {
        return 13;
    }
    if (f1_racer::format_lap_time(59.999F) != "1:00.00") {
        return 14;
    }
    if (f1_racer::format_gap_time(0.42F) != "+0.42") {
        return 15;
    }
    if (f1_racer::format_gap_time(12.34F) != "+12.34") {
        return 16;
    }
    return 0;
}

int test_tracks_and_art() {
    for (wope::u32 raw = 0U; raw < static_cast<wope::u32>(f1_racer::CircuitId::Count); ++raw) {
        const auto cid = static_cast<f1_racer::CircuitId>(raw);
        const auto track = f1_racer::build_track(cid);
        if (track.samples.size() != f1_racer::kSplineSamples || track.total_length <= 1500.0F) {
            std::fprintf(stderr, "Track %u invalid length: %.2f\n",
                         static_cast<unsigned>(cid), track.total_length);
            return 20;
        }

        // Bounds check.
        for (const auto& smp : track.samples) {
            if (smp.pos.x < 64.0F || smp.pos.x > 960.0F || smp.pos.y < 64.0F ||
                smp.pos.y > 704.0F) {
                std::fprintf(stderr, "Track %s sample out of bounds: (%.1f, %.1f)\n",
                             track.short_name, smp.pos.x, smp.pos.y);
                return 21;
            }
        }

        // Non-self-intersection check between non-adjacent same-layer samples
        // (different layers intentionally cross at overpass/underpass bridges).
        const wope::usize n = track.samples.size();
        const wope::f32 min_sep = 2.0F * track.road_half_width;
        for (wope::usize i = 0U; i < n; ++i) {
            for (wope::usize j = i + 32U; j < n; ++j) {
                if (track.samples[i].layer != track.samples[j].layer) {
                    continue;
                }
                const wope::usize wrap_dist = std::min(j - i, n - (j - i));
                if (wrap_dist < 32U) {
                    continue;
                }
                const wope::f32 d = wope::distance(track.samples[i].pos, track.samples[j].pos);
                if (d < min_sep) {
                    std::fprintf(stderr,
                                 "Track %s same-layer overlap (%zu,%zu) L%u: dist=%.2f < %.2f\n",
                                 track.short_name, i, j, static_cast<unsigned>(track.samples[i].layer),
                                 d, min_sep);
                    return 22;
                }
            }
        }

        // All 6 starting grid slots must sit on asphalt (or ice on Arctic) on Layer 0.
        const auto expected_surface =
            track.palette.is_ice_track ? f1_racer::SurfaceType::Ice : f1_racer::SurfaceType::Asphalt;
        for (wope::u32 slot = 0U; slot < f1_racer::kCarCount; ++slot) {
            if (track.grid_slots[slot].layer != f1_racer::kTrackLayerGround) {
                std::fprintf(stderr, "Track %s grid slot %u not on ground layer\n",
                             track.short_name, slot);
                return 23;
            }
            const auto q = track.sample_at(track.grid_slots[slot].pos, track.grid_slots[slot].layer);
            if (q.surface != expected_surface) {
                std::fprintf(stderr, "Track %s grid slot %u surface=%u (expected %u)\n",
                             track.short_name, slot, static_cast<unsigned>(q.surface),
                             static_cast<unsigned>(expected_surface));
                return 23;
            }
        }

        // Goal fences and pixel spectators must sit on both sides within track bounds.
        if (track.goal_fences.size() < 2U || track.goal_spectators.size() < 20U) {
            std::fprintf(stderr, "Track %s missing goal crowd: fences=%zu spectators=%zu\n",
                         track.short_name, track.goal_fences.size(), track.goal_spectators.size());
            return 29;
        }
        bool has_neg_side = false;
        bool has_pos_side = false;
        const wope::f32 max_x = static_cast<wope::f32>(f1_racer::kTrackWidth);
        const wope::f32 max_y = static_cast<wope::f32>(f1_racer::kTrackHeight);
        for (const auto& fence : track.goal_fences) {
            if (fence.start.x < 0.0F || fence.start.x > max_x || fence.start.y < 0.0F ||
                fence.start.y > max_y || fence.end.x < 0.0F || fence.end.x > max_x ||
                fence.end.y < 0.0F || fence.end.y > max_y) {
                std::fprintf(stderr, "Track %s goal fence out of bounds\n", track.short_name);
                return 29;
            }
        }
        for (const auto& spec : track.goal_spectators) {
            if (spec.pos.x < 0.0F || spec.pos.x > max_x || spec.pos.y < 0.0F ||
                spec.pos.y > max_y) {
                std::fprintf(stderr, "Track %s spectator out of bounds: (%.1f, %.1f)\n",
                             track.short_name, spec.pos.x, spec.pos.y);
                return 29;
            }
            if (spec.side < 0.0F) {
                has_neg_side = true;
            } else if (spec.side > 0.0F) {
                has_pos_side = true;
            }
        }
        if (!has_neg_side || !has_pos_side) {
            std::fprintf(stderr, "Track %s spectators missing one side of goal\n",
                         track.short_name);
            return 29;
        }

        // Art buffer checks (high-res 2x track texture with sub-grid spline refinement).
        const auto track_rgba = f1_racer::build_track_texture_rgba(track);
        const wope::usize expected_track_bytes =
            static_cast<wope::usize>(f1_racer::kTrackTexWidth) *
            static_cast<wope::usize>(f1_racer::kTrackTexHeight) * 4U;
        if (track_rgba.size() != expected_track_bytes) {
            return 24;
        }
        bool any_opaque = false;
        for (wope::usize i = 3U; i < track_rgba.size(); i += 1024U) {
            if (track_rgba[i] == 255U) {
                any_opaque = true;
                break;
            }
        }
        if (!any_opaque) {
            return 25;
        }

        // Overpass cutout texture validation (empty on flat tracks, strictly Cutout alpha on overpass tracks).
        const auto overpass_rgba = f1_racer::build_overpass_texture_rgba(track);
        if (!track.has_overpass) {
            if (!overpass_rgba.empty()) {
                return 25;
            }
        } else {
            if (overpass_rgba.size() != expected_track_bytes) {
                return 25;
            }
            bool ov_transparent = false;
            bool ov_opaque = false;
            for (wope::usize i = 3U; i < overpass_rgba.size(); i += 4U) {
                if (overpass_rgba[i] == 0U) {
                    ov_transparent = true;
                } else if (overpass_rgba[i] == 255U) {
                    ov_opaque = true;
                } else {
                    std::fprintf(stderr, "Overpass texture on %s violated Cutout alpha (%u)\n",
                                 track.short_name, static_cast<unsigned>(overpass_rgba[i]));
                    return 25;
                }
            }
            if (!ov_transparent || !ov_opaque) {
                std::fprintf(stderr, "Overpass texture on %s missing cutout pixels\n",
                             track.short_name);
                return 25;
            }
        }

        // Verify genuine sub-cell detail: adjacent high-res texels inside the same coarse
        // kGridCellSize cell must differ along curved track boundaries (no 2x2/4x4 blockiness).
        constexpr wope::u32 kTexPerGrid = f1_racer::kGridCellSize * f1_racer::kWorldArtScale;
        wope::u32 subcell_transitions = 0U;
        for (wope::u32 y = 0U; y < f1_racer::kTrackTexHeight; y += kTexPerGrid) {
            for (wope::u32 x = 0U; x + 1U < f1_racer::kTrackTexWidth; x += kTexPerGrid) {
                const wope::usize i0 =
                    (static_cast<wope::usize>(y) * f1_racer::kTrackTexWidth + x) * 4U;
                const wope::usize i1 = i0 + 4U;
                if (track_rgba[i0] != track_rgba[i1] || track_rgba[i0 + 1U] != track_rgba[i1 + 1U] ||
                    track_rgba[i0 + 2U] != track_rgba[i1 + 2U]) {
                    ++subcell_transitions;
                }
            }
        }
        if (subcell_transitions < 1000U) {
            std::fprintf(stderr, "Track %s lacks high-res sub-cell detail (%u transitions)\n",
                         track.short_name, subcell_transitions);
            return 25;
        }
    }

    const auto car_rgba = f1_racer::build_car_sheet_rgba();
    const wope::usize expected_car_bytes =
        static_cast<wope::usize>(f1_racer::kCarSheetWidth) *
        static_cast<wope::usize>(f1_racer::kCarSheetHeight) * 4U;
    if (car_rgba.size() != expected_car_bytes) {
        return 26;
    }
    bool saw_transparent = false;
    bool saw_opaque = false;
    for (wope::usize i = 3U; i < car_rgba.size(); i += 4U) {
        if (car_rgba[i] == 0U) {
            saw_transparent = true;
        } else if (car_rgba[i] == 255U) {
            saw_opaque = true;
        } else {
            return 27;  // Cutout-only transparency violated.
        }
    }
    if (!saw_transparent || !saw_opaque) {
        return 28;
    }
    return 0;
}

int test_physics_and_barriers() {
    const auto track = f1_racer::build_track(f1_racer::CircuitId::Monza);
    wope::ecs::World world{};
    wope::EventBus events{};
    auto& reg = world.registry();
    world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &track, events);

    const auto s0 = track.sample_at_distance(0.0F);
    const auto car = world.create_entity();
    reg.emplace<wope::components::TransformComponent>(
        car, wope::components::TransformComponent{.position = {s0.pos.x, s0.pos.y, 0.0F}});
    reg.emplace<f1_racer::CarIdentityComponent>(
        car, f1_racer::CarIdentityComponent{.car_index = 0U, .livery_index = 0U, .is_player = true});
    reg.emplace<f1_racer::CarInputComponent>(
        car, f1_racer::CarInputComponent{.throttle = 1.0F, .brake = 0.0F, .steer = 0.0F, .ers = false});
    reg.emplace<f1_racer::CarPhysicsComponent>(
        car, f1_racer::CarPhysicsComponent{.heading = std::atan2(s0.tangent.y, s0.tangent.x)});

    constexpr wope::f32 kDt = 1.0F / 60.0F;
    for (int i = 0; i < 60; ++i) {
        world.run_phase(wope::ecs::SystemPhase::Update, kDt);
    }
    const wope::f32 speed_no_ers = reg.get<f1_racer::CarPhysicsComponent>(car).forward_speed;
    if (speed_no_ers <= 80.0F) {
        return 30;
    }

    // ERS boost drains energy and increases speed.
    reg.get<f1_racer::CarInputComponent>(car).ers = true;
    for (int i = 0; i < 60; ++i) {
        world.run_phase(wope::ecs::SystemPhase::Update, kDt);
    }
    const auto& phys_ers = reg.get<f1_racer::CarPhysicsComponent>(car);
    if (phys_ers.ers_energy >= 0.90F || phys_ers.forward_speed <= speed_no_ers) {
        return 31;
    }

    // Braking slows car.
    reg.get<f1_racer::CarInputComponent>(car) = {.throttle = 0.0F, .brake = 1.0F, .steer = 0.0F, .ers = false};
    const wope::f32 before_brake = phys_ers.forward_speed;
    for (int i = 0; i < 30; ++i) {
        world.run_phase(wope::ecs::SystemPhase::Update, kDt);
    }
    if (reg.get<f1_racer::CarPhysicsComponent>(car).forward_speed >= before_brake * 0.5F) {
        return 32;
    }

    // Holding ERS alone implies full throttle in both decoding and physics.
    {
        wope::PlayerInputFrame ers_only_frame{};
        ers_only_frame.buttons = f1_racer::kInputBtnErs;
        const auto decoded = f1_racer::decode_f1_input(ers_only_frame);
        if (!decoded.ers || std::abs(decoded.throttle - 1.0F) > 1.0e-4F ||
            decoded.brake != 0.0F) {
            return 34;
        }

        reg.get<wope::components::TransformComponent>(car).position = {s0.pos.x, s0.pos.y, 0.0F};
        auto& p = reg.get<f1_racer::CarPhysicsComponent>(car);
        p.heading = std::atan2(s0.tangent.y, s0.tangent.x);
        p.velocity = {0.0F, 0.0F};
        p.forward_speed = 0.0F;
        p.ers_energy = 1.0F;
        p.ers_active = false;
        reg.get<f1_racer::CarInputComponent>(car) = {
            .throttle = 0.0F, .brake = 0.0F, .steer = 0.0F, .ers = true};
        for (int i = 0; i < 60; ++i) {
            world.run_phase(wope::ecs::SystemPhase::Update, kDt);
        }
        if (p.forward_speed <= 80.0F || p.ers_energy >= 0.90F) {
            return 35;
        }

        // Draining ERS completely while continuing to hold the button must NOT recharge it
        // (even while braking), until the ERS button is released.
        for (int i = 0; i < 180; ++i) {
            world.run_phase(wope::ecs::SystemPhase::Update, kDt);
        }
        if (p.ers_energy != 0.0F || p.ers_active) {
            return 36;
        }
        reg.get<f1_racer::CarInputComponent>(car) = {
            .throttle = 0.0F, .brake = 1.0F, .steer = 0.0F, .ers = true};
        for (int i = 0; i < 60; ++i) {
            world.run_phase(wope::ecs::SystemPhase::Update, kDt);
        }
        if (p.ers_energy != 0.0F || p.ers_active) {
            return 36;
        }

        // Holding ERS below the 5% activation threshold also prevents recharging.
        p.ers_energy = 0.03F;
        for (int i = 0; i < 30; ++i) {
            world.run_phase(wope::ecs::SystemPhase::Update, kDt);
        }
        if (std::abs(p.ers_energy - 0.03F) > 1.0e-5F || p.ers_active) {
            return 36;
        }

        // Releasing ERS resumes normal recharging.
        reg.get<f1_racer::CarInputComponent>(car).ers = false;
        for (int i = 0; i < 30; ++i) {
            world.run_phase(wope::ecs::SystemPhase::Update, kDt);
        }
        if (p.ers_energy <= 0.05F) {
            return 36;
        }
    }

    // Off-track grass slowdown check.
    const auto grass_pos = s0.pos + s0.normal * (track.road_half_width + 10.0F);
    reg.get<wope::components::TransformComponent>(car).position = {grass_pos.x, grass_pos.y, 0.0F};
    reg.get<f1_racer::CarPhysicsComponent>(car).velocity = s0.tangent * 180.0F;
    reg.get<f1_racer::CarPhysicsComponent>(car).forward_speed = 180.0F;
    reg.get<f1_racer::CarInputComponent>(car) = {.throttle = 1.0F, .brake = 0.0F, .steer = 0.0F, .ers = false};
    for (int i = 0; i < 90; ++i) {
        world.run_phase(wope::ecs::SystemPhase::Update, kDt);
    }
    if (reg.get<f1_racer::CarPhysicsComponent>(car).forward_speed >= 150.0F) {
        return 33;
    }

    // Drive straight into the barrier wall and confirm containment without NaN or escape.
    reg.get<f1_racer::CarPhysicsComponent>(car).heading = std::atan2(s0.normal.y, s0.normal.x);
    reg.get<f1_racer::CarPhysicsComponent>(car).velocity = s0.normal * 120.0F;
    for (int i = 0; i < 120; ++i) {
        world.run_phase(wope::ecs::SystemPhase::Update, kDt);
        const auto& tf = reg.get<wope::components::TransformComponent>(car);
        if (!std::isfinite(tf.position.x) || !std::isfinite(tf.position.y)) {
            return 34;
        }
        const auto q = track.sample_at({tf.position.x, tf.position.y});
        if (std::abs(q.signed_offset) > track.corridor_half_width + 0.5F) {
            return 35;
        }
    }

    // Verify sharp-corner Barrier SDF matches visible barriers with zero invisible walls
    // and valid inward normals on tight-hairpin tracks (Suzuka & Coral Beach).
    for (const auto cid : {f1_racer::CircuitId::Suzuka, f1_racer::CircuitId::Beach}) {
        const auto tr = f1_racer::build_track(cid);
        if (tr.barrier_sdf.quantized_values().size() !=
            static_cast<wope::usize>(f1_racer::kGridWidth) * f1_racer::kGridHeight) {
            return 37;
        }
        // Any point strictly inside the collision boundary (sdf in [5.5, 6.5] px) must have a
        // visible Barrier/outside cell within 8.5 px (proving no invisible V-tip wall), and
        // stepping inward along inward_normal must strictly increase signed_distance.
        constexpr wope::i32 kSearchR = 5;  // 5 cells = 10 px
        constexpr wope::f32 kCellF = static_cast<wope::f32>(f1_racer::kGridCellSize);
        for (wope::u32 gy = 6U; gy + 6U < f1_racer::kGridHeight; gy += 2U) {
            for (wope::u32 gx = 6U; gx + 6U < f1_racer::kGridWidth; gx += 2U) {
                const wope::Vec2 p{(static_cast<wope::f32>(gx) + 0.5F) * kCellF,
                                   (static_cast<wope::f32>(gy) + 0.5F) * kCellF};
                const auto bq = tr.sample_barrier(p);
                if (bq.signed_distance < 5.5F || bq.signed_distance > 6.5F) {
                    continue;
                }
                wope::f32 min_b_sq = 1.0e9F;
                for (wope::i32 dy = -kSearchR; dy <= kSearchR; ++dy) {
                    for (wope::i32 dx = -kSearchR; dx <= kSearchR; ++dx) {
                        const wope::u32 nx = static_cast<wope::u32>(static_cast<wope::i32>(gx) + dx);
                        const wope::u32 ny = static_cast<wope::u32>(static_cast<wope::i32>(gy) + dy);
                        const auto& nc = tr.grid[ny * f1_racer::kGridWidth + nx];
                        const wope::f32 nad =
                            std::abs(static_cast<wope::f32>(nc.signed_offset_q) / 16.0F);
                        if (nad >= tr.corridor_half_width) {
                            const wope::Vec2 bp{(static_cast<wope::f32>(nx) + 0.5F) * kCellF,
                                                (static_cast<wope::f32>(ny) + 0.5F) * kCellF};
                            min_b_sq = std::min(min_b_sq, wope::distance_sq(p, bp));
                        }
                    }
                }
                if (std::sqrt(min_b_sq) > 8.5F) {
                    std::fprintf(stderr,
                                 "Invisible wall detected on %s at (%.0f,%.0f): barrier dist=%.1f\n",
                                 tr.short_name, p.x, p.y, std::sqrt(min_b_sq));
                    return 38;
                }
                const auto inward_step = tr.sample_barrier(p + bq.inward_normal * 3.0F);
                if (inward_step.signed_distance <= bq.signed_distance + 1.0F) {
                    std::fprintf(stderr,
                                 "Bad barrier normal on %s at (%.0f,%.0f): sdf %.2f -> %.2f\n",
                                 tr.short_name, p.x, p.y, bq.signed_distance,
                                 inward_step.signed_distance);
                    return 39;
                }
            }
        }
    }

    // Dynamic drive-through test: a car grazing the sharp inner corner of Coral Beach at
    // (453, 619) — where the old centerline check triggered a phantom 18px invisible wall —
    // must pass through cleanly without barrier impact or damage.
    {
        const auto beach = f1_racer::build_track(f1_racer::CircuitId::Beach);
        const wope::Vec2 apex_clear{453.0F, 619.0F};
        const auto bq_check = beach.sample_barrier(apex_clear);
        if (bq_check.signed_distance <= 12.0F) {
            return 40;
        }
        wope::ecs::World bw{};
        wope::EventBus bev{};
        auto& breg = bw.registry();
        bw.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &beach, bev);
        const auto bcar = bw.create_entity();
        breg.emplace<wope::components::TransformComponent>(
            bcar, wope::components::TransformComponent{.position = {apex_clear.x, apex_clear.y, 0.0F}});
        breg.emplace<f1_racer::CarIdentityComponent>(
            bcar, f1_racer::CarIdentityComponent{.car_index = 0U, .is_player = true});
        breg.emplace<f1_racer::CarInputComponent>(
            bcar, f1_racer::CarInputComponent{.throttle = 1.0F});
        breg.emplace<f1_racer::CarPhysicsComponent>(
            bcar, f1_racer::CarPhysicsComponent{
                      .heading = 0.0F,
                      .velocity = {120.0F, 0.0F},
                      .forward_speed = 120.0F,
                  });
        for (int i = 0; i < 6; ++i) {
            bw.run_phase(wope::ecs::SystemPhase::Update, kDt);
        }
        const auto& bph = breg.get<f1_racer::CarPhysicsComponent>(bcar);
        if (bph.hit_cooldown > 0.0F || bph.health < bph.max_health) {
            return 41;
        }
    }
    return 0;
}

int test_ice_physics() {
    auto run_surface_test = [](f1_racer::CircuitId cid,
                               wope::f32 init_speed,
                               const f1_racer::CarInputComponent& input,
                               int ticks) -> f1_racer::CarPhysicsComponent {
        const auto track = f1_racer::build_track(cid);
        wope::ecs::World world{};
        wope::EventBus events{};
        auto& reg = world.registry();
        world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &track,
                                                     events);

        const auto s0 = track.sample_at_distance(0.0F);
        const auto car = world.create_entity();
        reg.emplace<wope::components::TransformComponent>(
            car, wope::components::TransformComponent{.position = {s0.pos.x, s0.pos.y, 0.0F}});
        reg.emplace<f1_racer::CarIdentityComponent>(
            car,
            f1_racer::CarIdentityComponent{.car_index = 0U, .livery_index = 0U, .is_player = true});
        reg.emplace<f1_racer::CarInputComponent>(car, input);
        reg.emplace<f1_racer::CarPhysicsComponent>(
            car, f1_racer::CarPhysicsComponent{
                     .heading = std::atan2(s0.tangent.y, s0.tangent.x),
                     .velocity = s0.tangent * init_speed,
                     .forward_speed = init_speed,
                 });

        constexpr wope::f32 kDt = 1.0F / 60.0F;
        for (int i = 0; i < ticks; ++i) {
            world.run_phase(wope::ecs::SystemPhase::Update, kDt);
        }
        return reg.get<f1_racer::CarPhysicsComponent>(car);
    };

    // Turning at speed: ice produces substantially more lateral slip and triggers drifting.
    const f1_racer::CarInputComponent turn_in{
        .throttle = 0.5F, .brake = 0.0F, .steer = 1.0F, .ers = false};
    const auto asphalt_turn = run_surface_test(f1_racer::CircuitId::Monza, 140.0F, turn_in, 18);
    const auto ice_turn = run_surface_test(f1_racer::CircuitId::Arctic, 140.0F, turn_in, 18);
    if (ice_turn.surface != f1_racer::SurfaceType::Ice ||
        asphalt_turn.surface != f1_racer::SurfaceType::Asphalt) {
        std::fprintf(stderr, "Ice physics unexpected surface: asphalt=%u ice=%u\n",
                     static_cast<unsigned>(asphalt_turn.surface),
                     static_cast<unsigned>(ice_turn.surface));
        return 36;
    }
    if (std::abs(ice_turn.lateral_speed) <= std::abs(asphalt_turn.lateral_speed) * 1.8F ||
        !ice_turn.drifting) {
        std::fprintf(stderr,
                     "Ice turn slip insufficient: asphalt_lat=%.2f ice_lat=%.2f drifting=%d\n",
                     asphalt_turn.lateral_speed, ice_turn.lateral_speed, ice_turn.drifting ? 1 : 0);
        return 37;
    }

    // Braking: ice retains significantly more speed over the same braking window.
    const f1_racer::CarInputComponent brake_in{
        .throttle = 0.0F, .brake = 1.0F, .steer = 0.0F, .ers = false};
    const auto asphalt_brake = run_surface_test(f1_racer::CircuitId::Monza, 150.0F, brake_in, 20);
    const auto ice_brake = run_surface_test(f1_racer::CircuitId::Arctic, 150.0F, brake_in, 20);
    if (ice_brake.forward_speed <= asphalt_brake.forward_speed + 15.0F) {
        std::fprintf(stderr, "Ice braking too strong: asphalt_fwd=%.2f ice_fwd=%.2f\n",
                     asphalt_brake.forward_speed, ice_brake.forward_speed);
        return 38;
    }

    // Coasting drag: ice decelerates more slowly than asphalt.
    const f1_racer::CarInputComponent coast_in{
        .throttle = 0.0F, .brake = 0.0F, .steer = 0.0F, .ers = false};
    const auto asphalt_coast = run_surface_test(f1_racer::CircuitId::Monza, 150.0F, coast_in, 30);
    const auto ice_coast = run_surface_test(f1_racer::CircuitId::Arctic, 150.0F, coast_in, 30);
    if (ice_coast.forward_speed <= asphalt_coast.forward_speed) {
        std::fprintf(stderr, "Ice coasting drag too high: asphalt_fwd=%.2f ice_fwd=%.2f\n",
                     asphalt_coast.forward_speed, ice_coast.forward_speed);
        return 39;
    }
    return 0;
}

int test_anti_cheat_sectors() {
    const auto track = f1_racer::build_track(f1_racer::CircuitId::Monza);
    wope::ecs::World world{};
    wope::EventBus events{};
    LapEventRecorder rec{};
    events.dispatcher().sink<f1_racer::LapCompletedEvent>().connect<&LapEventRecorder::on_lap>(&rec);
    auto& reg = world.registry();

    const auto state_e = world.create_entity();
    reg.emplace<f1_racer::RaceStateComponent>(state_e);
    world.add_system<f1_racer::RaceTimingSystem>(wope::ecs::SystemPhase::Update, &track, events,
                                                 state_e);

    const auto car = world.create_entity();
    const wope::f32 L = track.total_length;
    const auto p_start = track.sample_at_distance(L - 10.0F).pos;
    reg.emplace<wope::components::TransformComponent>(
        car, wope::components::TransformComponent{.position = {p_start.x, p_start.y, 0.0F}});
    reg.emplace<f1_racer::CarIdentityComponent>(
        car, f1_racer::CarIdentityComponent{.car_index = 0U, .livery_index = 0U, .is_player = true});
    reg.emplace<f1_racer::RacerTimingComponent>(
        car, f1_racer::RacerTimingComponent{.prev_spline_s = L - 10.0F, .curr_spline_s = L - 10.0F});

    auto step_to_s = [&](wope::f32 s, wope::f32 dt) {
        const auto p = track.sample_at_distance(s).pos;
        reg.get<wope::components::TransformComponent>(car).position = {p.x, p.y, 0.0F};
        world.run_phase(wope::ecs::SystemPhase::Update, dt);
        events.flush();
    };

    // Oscillate across start/finish without sectors -> 0 laps.
    step_to_s(10.0F, 0.5F);
    step_to_s(L - 10.0F, 0.5F);
    step_to_s(12.0F, 0.5F);
    step_to_s(L - 12.0F, 0.5F);
    if (reg.get<f1_racer::RacerTimingComponent>(car).laps_completed != 0U || !rec.laps.empty()) {
        return 40;
    }

    // Complete ordered sectors 1 -> 2 -> 3 -> finish line wrap -> 1 lap!
    step_to_s(0.35F * L, 4.0F);
    step_to_s(0.68F * L, 4.0F);
    step_to_s(0.95F * L, 4.0F);
    step_to_s(8.0F, 1.0F);

    const auto& timing = reg.get<f1_racer::RacerTimingComponent>(car);
    const auto& state = reg.get<f1_racer::RaceStateComponent>(state_e);
    if (timing.laps_completed != 1U || timing.lap_times.size() != 1U || timing.lap_times[0] <= 0.0F) {
        return 41;
    }
    if (rec.laps.size() != 1U || state.lap_log.size() != 1U) {
        return 42;
    }
    return 0;
}

int test_full_ai_races() {
    constexpr wope::f32 kDt = 1.0F / 60.0F;
    constexpr wope::u32 kMaxTicks = 12000U;  // 200 simulated seconds max.

    for (wope::u32 raw = 0U; raw < static_cast<wope::u32>(f1_racer::CircuitId::Count); ++raw) {
        const auto cid = static_cast<f1_racer::CircuitId>(raw);
        const auto track = f1_racer::build_track(cid);
        wope::ecs::World world{};
        wope::EventBus events{};
        LapEventRecorder rec{};
        events.dispatcher().sink<f1_racer::LapCompletedEvent>().connect<&LapEventRecorder::on_lap>(
            &rec);
        events.dispatcher().sink<f1_racer::RaceFinishedEvent>().connect<&LapEventRecorder::on_finish>(
            &rec);
        auto& reg = world.registry();

        const auto state_e = world.create_entity();
        reg.emplace<f1_racer::RaceStateComponent>(state_e);
        world.add_system<f1_racer::AIRacerSystem>(wope::ecs::SystemPhase::Update, &track);
        world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &track,
                                                     events);
        world.add_system<f1_racer::RaceTimingSystem>(wope::ecs::SystemPhase::Update, &track,
                                                     events, state_e);

        std::array<entt::entity, f1_racer::kCarCount> cars{};
        spawn_cars(world, track, true, cars);

        for (wope::u32 tick = 0U; tick < kMaxTicks; ++tick) {
            world.run_phase(wope::ecs::SystemPhase::Update, kDt);
            events.flush();
            bool all_done = true;
            for (auto c : cars) {
                if (!reg.get<f1_racer::RacerTimingComponent>(c).finished) {
                    all_done = false;
                    break;
                }
            }
            if (all_done) {
                break;
            }
        }

        const auto& state = reg.get<f1_racer::RaceStateComponent>(state_e);
        wope::f32 min_lap = std::numeric_limits<wope::f32>::max();
        for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
            const auto& t = reg.get<f1_racer::RacerTimingComponent>(cars[i]);
            if (!t.finished || t.dnf || t.laps_completed != f1_racer::kTotalLaps ||
                t.lap_times.size() != f1_racer::kTotalLaps) {
                std::fprintf(stderr,
                             "Circuit %s car %u failed to finish: finished=%d laps=%u s=%.1f\n",
                             track.short_name, i, t.finished ? 1 : 0, t.laps_completed,
                             t.curr_spline_s);
                return 50;
            }
            for (wope::f32 lt : t.lap_times) {
                if (lt <= 8.0F || lt >= 45.0F) {
                    std::fprintf(stderr, "Circuit %s car %u unrealistic lap %.2fs\n",
                                 track.short_name, i, lt);
                    return 51;
                }
                min_lap = std::min(min_lap, lt);
            }
        }

        if (state.lap_log.size() != f1_racer::kCarCount * f1_racer::kTotalLaps ||
            rec.laps.size() != state.lap_log.size()) {
            return 52;
        }
        if (std::abs(state.overall_best_lap - min_lap) > 0.001F) {
            return 53;
        }

        // Verify standings strictly sorted by finish_time ascending.
        wope::f32 prev_time = -1.0F;
        for (wope::u32 pos = 0U; pos < f1_racer::kCarCount; ++pos) {
            const wope::u32 ci = state.standings[pos];
            const auto& t = reg.get<f1_racer::RacerTimingComponent>(cars[ci]);
            if (t.finish_time < prev_time) {
                return 54;
            }
            prev_time = t.finish_time;
        }
    }
    return 0;
}

int test_finish_remaining_ai_helper() {
    const auto track = f1_racer::build_track(f1_racer::CircuitId::Suzuka);
    wope::ecs::World world{};
    wope::EventBus events{};
    auto& reg = world.registry();

    const auto state_e = world.create_entity();
    reg.emplace<f1_racer::RaceStateComponent>(state_e);
    world.add_system<f1_racer::AIRacerSystem>(wope::ecs::SystemPhase::Update, &track);
    world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &track, events);
    world.add_system<f1_racer::RaceTimingSystem>(wope::ecs::SystemPhase::Update, &track, events,
                                                 state_e);

    std::array<entt::entity, f1_racer::kCarCount> cars{};
    spawn_cars(world, track, true, cars);

    // Run until only 1 car finishes.
    for (wope::u32 tick = 0U; tick < 10000U; ++tick) {
        world.run_phase(wope::ecs::SystemPhase::Update, 1.0F / 60.0F);
        events.flush();
        wope::u32 done = 0U;
        for (auto c : cars) {
            if (reg.get<f1_racer::RacerTimingComponent>(c).finished) {
                ++done;
            }
        }
        if (done >= 1U) {
            break;
        }
    }

    f1_racer::finish_remaining_ai_racers(reg, track, events);
    const auto& state = reg.get<f1_racer::RaceStateComponent>(state_e);
    if (!state.results_logged || state.lap_log.size() != f1_racer::kCarCount * f1_racer::kTotalLaps) {
        return 60;
    }
    wope::f32 prev_time = -1.0F;
    for (wope::u32 pos = 0U; pos < f1_racer::kCarCount; ++pos) {
        const auto& t = reg.get<f1_racer::RacerTimingComponent>(cars[state.standings[pos]]);
        if (!t.finished || t.lap_times.size() != f1_racer::kTotalLaps || t.finish_time < prev_time) {
            return 61;
        }
        prev_time = t.finish_time;
    }
    return 0;
}

int test_input_frame_roundtrip() {
    const std::array<f1_racer::CarInputComponent, 7> cases = {{
        {.throttle = 0.0F, .brake = 0.0F, .steer = 0.0F, .ers = false},
        {.throttle = 1.0F, .brake = 0.0F, .steer = -1.0F, .ers = true},
        {.throttle = 0.0F, .brake = 1.0F, .steer = 1.0F, .ers = false},
        {.throttle = 1.0F, .brake = 1.0F, .steer = 0.5F, .ers = true},
        {.throttle = 1.0F, .brake = 0.0F, .steer = -0.35F, .ers = false},
        {.throttle = 0.55F, .brake = 0.0F, .steer = 0.25F, .ers = false},
        {.throttle = 0.0F, .brake = 0.40F, .steer = -0.25F, .ers = false},
    }};

    for (const auto& src : cases) {
        const wope::PlayerInputFrame wire = f1_racer::encode_f1_input(src);
        const f1_racer::CarInputComponent dst = f1_racer::decode_f1_input(wire);
        if (std::abs(dst.throttle - src.throttle) > 0.02F ||
            std::abs(dst.brake - src.brake) > 0.02F || dst.ers != src.ers) {
            std::fprintf(stderr, "Input roundtrip mismatch: throttle=%.3f/%.3f brake=%.3f/%.3f\n",
                         src.throttle, dst.throttle, src.brake, dst.brake);
            return 70;
        }
        if (std::abs(dst.steer - src.steer) > 0.02F) {
            std::fprintf(stderr, "Input steer mismatch: src=%.3f dst=%.3f\n", src.steer, dst.steer);
            return 71;
        }
    }

    const wope::u64 raw_upper = 0xDEADBEEF12345600ULL;
    for (wope::u32 raw = 0U; raw < static_cast<wope::u32>(f1_racer::CircuitId::Count); ++raw) {
        const auto cid = static_cast<f1_racer::CircuitId>(raw);
        const wope::u64 encoded = f1_racer::encode_match_seed(cid, raw_upper);
        if (f1_racer::decode_match_circuit(encoded) != cid) {
            return 72;
        }
        if ((encoded & ~0xFFULL) != (raw_upper & ~0xFFULL)) {
            return 73;
        }
    }
    if (f1_racer::decode_match_circuit(0x00FFULL) != f1_racer::CircuitId::Monza) {
        return 74;
    }
    return 0;
}

void spawn_mp_cars(wope::ecs::World& world,
                   const f1_racer::TrackData& track,
                   f1_racer::RaceStateComponent& state,
                   wope::u32 human_count,
                   wope::u32 local_car_index,
                   std::array<entt::entity, f1_racer::kCarCount>& out_cars) {
    auto& reg = world.registry();
    const auto& roster = f1_racer::get_driver_roster();
    for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
        const auto& slot = track.grid_slots[i];
        const auto& profile = roster[i];
        const auto car = world.create_entity();
        out_cars[i] = car;
        reg.emplace<wope::components::TransformComponent>(
            car, wope::components::TransformComponent{.position = {slot.pos.x, slot.pos.y, 0.0F}});
        reg.emplace<f1_racer::CarIdentityComponent>(
            car, f1_racer::CarIdentityComponent{
                     .car_index = i,
                     .livery_index = profile.livery_index,
                     .is_player = (i == local_car_index),
                     .is_human = (i < human_count),
                 });
        reg.emplace<f1_racer::CarInputComponent>(car);
        reg.emplace<f1_racer::CarPhysicsComponent>(
            car, f1_racer::CarPhysicsComponent{.heading = slot.heading, .layer = slot.layer});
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
}

wope::PlayerInputFrame make_test_driver_input(wope::u32 peer_slot, wope::u32 tick) {
    const wope::f32 wave = std::sin(static_cast<wope::f32>(tick + peer_slot * 17U) * 0.08F);
    f1_racer::CarInputComponent cmd{};
    cmd.throttle = ((tick + peer_slot * 11U) % 90U < 78U) ? 1.0F : 0.0F;
    cmd.brake = ((tick + peer_slot * 11U) % 90U >= 84U) ? 1.0F : 0.0F;
    cmd.steer = std::clamp(wave * 0.65F, -1.0F, 1.0F);
    cmd.ers = ((tick + peer_slot * 23U) % 120U < 20U);
    return f1_racer::encode_f1_input(cmd);
}

int test_simulation_snapshot_determinism() {
    const auto track = f1_racer::build_track(f1_racer::CircuitId::Monza);
    wope::ecs::World world{};
    wope::EventBus events{};
    auto& reg = world.registry();

    const auto state_e = world.create_entity();
    auto& state = reg.emplace<f1_racer::RaceStateComponent>(state_e);
    state.circuit_id = f1_racer::CircuitId::Monza;
    state.phase = f1_racer::RacePhase::GridCountdown;
    state.is_multiplayer = true;
    state.human_count = 2U;
    state.local_car_index = 0U;
    state.rng = wope::DeterministicRng{0x11223344ULL};

    std::array<entt::entity, f1_racer::kCarCount> cars{};
    spawn_mp_cars(world, track, state, 2U, 0U, cars);

    f1_racer::F1Simulation sim{reg, events};
    sim.reset(
        f1_racer::F1SimConfig{
            .circuit_id = f1_racer::CircuitId::Monza,
            .match_seed = 0x11223300ULL,
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .total_laps = f1_racer::kTotalLaps,
        },
        &track, state_e, cars);

    for (wope::u32 tick = 0U; tick < 240U; ++tick) {
        const std::array<wope::PlayerInputFrame, 2> frame = {
            make_test_driver_input(0U, tick),
            make_test_driver_input(1U, tick),
        };
        sim.advance_tick(tick, frame);
    }
    if (reg.get<f1_racer::RaceStateComponent>(state_e).phase != f1_racer::RacePhase::Racing) {
        return 80;
    }

    std::vector<wope::u8> snap{};
    wope::net::ByteWriter writer{snap};
    sim.save_state(writer);
    const wope::u64 h1 = wope::net::compute_simulation_hash(sim);

    for (wope::u32 tick = 240U; tick < 300U; ++tick) {
        const std::array<wope::PlayerInputFrame, 2> frame = {
            make_test_driver_input(0U, tick),
            make_test_driver_input(1U, tick),
        };
        sim.advance_tick(tick, frame);
    }
    const wope::u64 h2 = wope::net::compute_simulation_hash(sim);
    if (h2 == h1) {
        return 81;
    }

    wope::net::ByteReader reader{snap};
    if (!sim.load_state(reader)) {
        return 82;
    }
    if (wope::net::compute_simulation_hash(sim) != h1) {
        return 83;
    }

    for (wope::u32 tick = 240U; tick < 300U; ++tick) {
        const std::array<wope::PlayerInputFrame, 2> frame = {
            make_test_driver_input(0U, tick),
            make_test_driver_input(1U, tick),
        };
        sim.advance_tick(tick, frame);
    }
    if (wope::net::compute_simulation_hash(sim) != h2) {
        return 84;
    }
    return 0;
}

int test_multiplayer_rollback_zero_desync() {
    constexpr wope::u32 kPeerCount = 3U;
    constexpr wope::u32 kTargetTicks = 600U;
    const std::array<wope::net::PeerId, kPeerCount> peer_ids = {10U, 20U, 30U};

    wope::net::LoopbackNetwork net{wope::net::SimulatedLinkConfig{
        .base_latency_ms = 60U,
        .jitter_ms = 20U,
        .packet_loss_rate = 0.12F,
        .rng_seed = 0x51A1C0DEULL,
    }};

    const wope::net::SessionConfig sess_cfg{
        .max_players = f1_racer::kCarCount,
        .input_delay = 2U,
        .max_rollback_frames = 12U,
        .checksum_interval = 30U,
        .heartbeat_interval_s = 0.5F,
        .disconnect_timeout_s = 8.0F,
    };

    std::array<std::unique_ptr<wope::net::LoopbackTransport>, kPeerCount> transports{};
    std::array<std::unique_ptr<wope::net::SessionManager>, kPeerCount> sessions{};
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        transports[p] = std::make_unique<wope::net::LoopbackTransport>(net, peer_ids[p]);
        sessions[p] = std::make_unique<wope::net::SessionManager>(*transports[p], sess_cfg);
    }

    if (!sessions[0]->create_room("F1GP")) {
        return 90;
    }
    if (!sessions[1]->join_room(peer_ids[0], "F1GP") ||
        !sessions[2]->join_room(peer_ids[0], "F1GP")) {
        return 91;
    }

    for (wope::u32 step = 0U; step < 300U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->state() == wope::net::SessionState::Lobby &&
            sessions[1]->state() == wope::net::SessionState::Lobby &&
            sessions[2]->state() == wope::net::SessionState::Lobby &&
            sessions[0]->occupied_count() == kPeerCount) {
            break;
        }
    }
    if (sessions[0]->occupied_count() != kPeerCount ||
        sessions[1]->state() != wope::net::SessionState::Lobby ||
        sessions[2]->state() != wope::net::SessionState::Lobby) {
        return 92;
    }

    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        sessions[p]->set_local_ready(true);
    }
    for (wope::u32 step = 0U; step < 300U && !sessions[0]->all_ready(); ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
    }
    if (!sessions[0]->all_ready()) {
        return 93;
    }

    const wope::u64 match_seed =
        f1_racer::encode_match_seed(f1_racer::CircuitId::Monza, 0xF1202600ULL);
    if (!sessions[0]->start_match(match_seed)) {
        return 94;
    }

    for (wope::u32 step = 0U; step < 300U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->state() == wope::net::SessionState::InGame &&
            sessions[1]->state() == wope::net::SessionState::InGame &&
            sessions[2]->state() == wope::net::SessionState::InGame) {
            break;
        }
    }
    if (sessions[0]->state() != wope::net::SessionState::InGame ||
        sessions[1]->state() != wope::net::SessionState::InGame ||
        sessions[2]->state() != wope::net::SessionState::InGame) {
        return 95;
    }

    struct PeerRig {
        f1_racer::TrackData track{};
        wope::ecs::World world{};
        wope::EventBus events{};
        entt::entity state_e{entt::null};
        std::array<entt::entity, f1_racer::kCarCount> cars{
            entt::null, entt::null, entt::null, entt::null, entt::null, entt::null};
        std::unique_ptr<f1_racer::F1Simulation> sim{};
        std::unique_ptr<wope::net::RollbackSession> rb{};
    };

    std::array<std::unique_ptr<PeerRig>, kPeerCount> rigs{};
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        const wope::net::RollbackConfig rb_cfg = sessions[p]->build_rollback_config();
        const wope::u64 peer_seed = sessions[p]->match_seed();
        const f1_racer::CircuitId cid = f1_racer::decode_match_circuit(peer_seed);

        auto rig = std::make_unique<PeerRig>();
        rig->track = f1_racer::build_track(cid);
        rig->state_e = rig->world.create_entity();
        auto& state = rig->world.registry().emplace<f1_racer::RaceStateComponent>(rig->state_e);
        state.circuit_id = cid;
        state.phase = f1_racer::RacePhase::GridCountdown;
        state.is_multiplayer = true;
        state.human_count = rb_cfg.player_count;
        state.local_car_index = rb_cfg.local_player_index;
        state.rng = wope::DeterministicRng{peer_seed ^ 0xA5A55A5AF1C4ULL};

        spawn_mp_cars(rig->world, rig->track, state, rb_cfg.player_count,
                      rb_cfg.local_player_index, rig->cars);

        rig->sim = std::make_unique<f1_racer::F1Simulation>(rig->world.registry(), rig->events);
        rig->sim->reset(
            f1_racer::F1SimConfig{
                .circuit_id = cid,
                .match_seed = peer_seed,
                .is_multiplayer = true,
                .human_count = rb_cfg.player_count,
                .local_player_slot = rb_cfg.local_player_index,
                .total_laps = f1_racer::kTotalLaps,
            },
            &rig->track, rig->state_e, rig->cars);
        rig->rb = std::make_unique<wope::net::RollbackSession>(*rig->sim, *transports[p], rb_cfg);
        rigs[p] = std::move(rig);
    }

    for (wope::u32 iter = 0U; iter < 2400U; ++iter) {
        net.advance_time_ms(16U);
        bool all_done = true;
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            if (iter < 30U) {
                sessions[p]->update(0.016F);
            }
            const wope::u32 cur = rigs[p]->rb->stats().current_tick;
            if (cur < kTargetTicks) {
                all_done = false;
                (void)rigs[p]->rb->advance_frame(make_test_driver_input(p, cur));
            } else {
                rigs[p]->rb->poll_network();
            }
        }
        if (all_done) {
            break;
        }
    }

    for (wope::u32 flush = 0U; flush < 40U; ++flush) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            rigs[p]->rb->poll_network();
        }
    }

    wope::u32 total_rollbacks = 0U;
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        const auto& st = rigs[p]->rb->stats();
        total_rollbacks += st.rollback_count;
        if (st.current_tick != kTargetTicks) {
            std::fprintf(stderr, "Peer %u stalled at tick %u\n", p, st.current_tick);
            return 96;
        }
        if (st.desync_count != 0U) {
            std::fprintf(stderr, "Peer %u detected %u desyncs\n", p, st.desync_count);
            return 97;
        }
    }
    if (total_rollbacks == 0U) {
        std::fprintf(stderr, "Expected rollbacks under 60ms latency + 12%% loss\n");
        return 98;
    }

    const wope::u64 h0 = wope::net::compute_simulation_hash(*rigs[0]->sim);
    const wope::u64 h1 = wope::net::compute_simulation_hash(*rigs[1]->sim);
    const wope::u64 h2 = wope::net::compute_simulation_hash(*rigs[2]->sim);
    if (h0 != h1 || h0 != h2) {
        std::fprintf(stderr, "Hash mismatch: %llu vs %llu vs %llu\n",
                     static_cast<unsigned long long>(h0), static_cast<unsigned long long>(h1),
                     static_cast<unsigned long long>(h2));
        return 99;
    }
    return 0;
}

int test_web_transport_native() {
    using wope::net::WebNetCommandType;
    using wope::net::WebTransport;

    const auto c_host = WebTransport::parse_command_line("HOST|42|0|ABCD|0|0");
    if (c_host.type != WebNetCommandType::HostRoom || c_host.local_peer != 42U ||
        c_host.room_code != "ABCD") {
        return 100;
    }
    const auto c_join = WebTransport::parse_command_line("JOIN|99|42|WXYZ|0|0");
    if (c_join.type != WebNetCommandType::JoinRoom || c_join.local_peer != 99U ||
        c_join.host_peer != 42U || c_join.room_code != "WXYZ") {
        return 101;
    }
    const auto c_ready = WebTransport::parse_command_line("READY|99|0|WXYZ|0|1");
    const auto c_start = WebTransport::parse_command_line("START|42|0|WXYZ|0|0");
    const auto c_leave = WebTransport::parse_command_line("LEAVE|99|0||0|0");
    const auto c_circ = WebTransport::parse_command_line("CIRCUIT|42|0|WXYZ|2|0");
    const auto c_stage = WebTransport::parse_command_line("STAGE|42|0|WXYZ|1|0");
    const auto c_rematch = WebTransport::parse_command_line("REMATCH|42|0|WXYZ|0|0");
    const auto c_bad = WebTransport::parse_command_line("NOPE|1|2|3|4|5");
    if (c_ready.type != WebNetCommandType::SetReady || !c_ready.arg_bool ||
        c_start.type != WebNetCommandType::StartMatch ||
        c_leave.type != WebNetCommandType::LeaveRoom ||
        c_circ.type != WebNetCommandType::SelectStage || c_circ.arg_u32 != 2U ||
        c_stage.type != WebNetCommandType::SelectStage || c_stage.arg_u32 != 1U ||
        c_rematch.type != WebNetCommandType::ReturnToLobby ||
        c_bad.type != WebNetCommandType::None) {
        return 102;
    }

    WebTransport tp{10U};
    tp.set_peer_rtt_ms(20U, 37U);
    if (tp.peer_rtt_ms(20U) != 37U || tp.peer_rtt_ms(999U) != 0U) {
        return 103;
    }

    tp.inject_ui_command(c_host);
    std::vector<wope::net::WebNetCommand> cmds{};
    tp.poll_ui_commands(cmds);
    if (cmds.size() != 1U || cmds[0].type != WebNetCommandType::HostRoom) {
        return 104;
    }

    const std::array<wope::u8, 3> raw = {0x11U, 0x22U, 0x33U};
    tp.inject_incoming_packet(20U, raw);
    std::vector<wope::net::NetPacket> pkts{};
    tp.poll_packets(pkts);
    if (pkts.size() != 1U || pkts[0].from_peer != 20U || pkts[0].payload.size() != 3U ||
        pkts[0].payload[1] != 0x22U) {
        return 105;
    }

    // Verify native SessionManager handshake over WebTransport packet injection.
    wope::net::SessionManager host_sm{
        tp, wope::net::SessionConfig{.max_players = f1_racer::kCarCount}};
    if (!host_sm.create_room("F1GP")) {
        return 106;
    }
    wope::net::JoinRequestPacket req{.room_code = {'F', '1', 'G', 'P'}, .client_peer = 20U};
    std::vector<wope::u8> wire{};
    wope::net::encode_join_request(req, wire);
    tp.inject_incoming_packet(20U, wire);
    host_sm.update(0.016F);
    if (host_sm.occupied_count() != 2U) {
        return 106;
    }
    return 0;
}

int test_multiplayer_disconnect_ai_takeover() {
    const auto track = f1_racer::build_track(f1_racer::CircuitId::Monza);
    wope::ecs::World world{};
    wope::EventBus events{};
    auto& reg = world.registry();

    const auto state_e = world.create_entity();
    auto& state = reg.emplace<f1_racer::RaceStateComponent>(state_e);
    state.circuit_id = f1_racer::CircuitId::Monza;
    state.phase = f1_racer::RacePhase::Racing;
    state.is_multiplayer = true;
    state.human_count = 2U;
    state.local_car_index = 0U;
    state.rng = wope::DeterministicRng{0x22334455ULL};

    std::array<entt::entity, f1_racer::kCarCount> cars{};
    spawn_mp_cars(world, track, state, 2U, 0U, cars);

    f1_racer::F1Simulation sim{reg, events};
    sim.reset(
        f1_racer::F1SimConfig{
            .circuit_id = f1_racer::CircuitId::Monza,
            .match_seed = 0x22334400ULL,
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .total_laps = f1_racer::kTotalLaps,
        },
        &track, state_e, cars);

    wope::net::WebTransport tp{10U};
    wope::net::RollbackConfig rcfg{};
    rcfg.player_count = 2U;
    rcfg.local_player_index = 0U;
    rcfg.player_peers = {10U, 20U};
    rcfg.host_peer = 10U;
    rcfg.disconnect_timeout_s = 5.0F;
    wope::net::RollbackSession rb{sim, tp, rcfg};

    std::vector<wope::u8> lv_wire{};
    wope::net::encode_leave_room(wope::net::LeaveRoomPacket{.player_slot = 1U}, lv_wire);
    tp.inject_incoming_packet(20U, lv_wire);

    for (wope::u32 i = 0U; i < 20U; ++i) {
        (void)rb.advance_frame(make_test_driver_input(0U, i), 1.0F / 60.0F);
    }
    if (rb.stats().current_tick != 20U || rb.stats().stall_frames != 0U) {
        return 107;
    }
    if ((rb.stats().disconnected_mask & 2U) == 0U) {
        return 108;
    }
    if (!reg.get<f1_racer::AIControllerComponent>(cars[1]).autopilot_enabled) {
        return 109;
    }
    return 0;
}

int test_damage_smoke_and_explosion() {
    struct SfxRecorder {
        bool saw_explosion{false};
        bool explosion_has_pos{false};
        void on_sfx(const f1_racer::SfxEvent& ev) {
            if (ev.id == f1_racer::SfxId::Explosion) {
                saw_explosion = true;
                explosion_has_pos = ev.has_pos;
            }
        }
    };

    const auto track = f1_racer::build_track(f1_racer::CircuitId::Monza);
    wope::ecs::World world{};
    wope::EventBus events{};
    SfxRecorder sfx{};
    events.dispatcher().sink<f1_racer::SfxEvent>().connect<&SfxRecorder::on_sfx>(&sfx);
    auto& reg = world.registry();

    const auto state_e = world.create_entity();
    reg.emplace<f1_racer::RaceStateComponent>(state_e);
    world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &track, events);
    f1_racer::CarVisualSyncSystem visual_sys{state_e, entt::null};

    const auto s0 = track.sample_at_distance(0.0F);
    const auto car = world.create_entity();
    const wope::Vec2 wall_pos = s0.pos + s0.normal * (track.corridor_half_width - 7.0F);
    reg.emplace<wope::components::TransformComponent>(
        car, wope::components::TransformComponent{.position = {wall_pos.x, wall_pos.y, 0.0F}});
    reg.emplace<wope::components::SpriteComponent>(car);
    reg.emplace<f1_racer::CarIdentityComponent>(
        car, f1_racer::CarIdentityComponent{.car_index = 0U, .livery_index = 0U, .is_player = true});
    reg.emplace<f1_racer::CarInputComponent>(
        car, f1_racer::CarInputComponent{.throttle = 1.0F, .brake = 0.0F, .steer = 0.0F});
    reg.emplace<f1_racer::CarPhysicsComponent>(
        car, f1_racer::CarPhysicsComponent{
                 .heading = std::atan2(s0.normal.y, s0.normal.x),
                 .velocity = s0.normal * 160.0F,
                 .forward_speed = 160.0F,
                 .health = 100.0F,
             });
    reg.emplace<f1_racer::RacerTimingComponent>(car);

    // First hard barrier hit deals damage without destroying the car immediately.
    world.run_phase(wope::ecs::SystemPhase::Update, 1.0F / 60.0F);
    events.flush();
    auto& phys = reg.get<f1_racer::CarPhysicsComponent>(car);
    if (phys.health >= 100.0F || phys.destroyed) {
        return 110;
    }

    // Drop health below 45% and verify smoke particles emit into fx_particles.
    phys.health = 20.0F;
    reg.get<f1_racer::RaceStateComponent>(state_e).fx_particles.clear();
    for (int i = 0; i < 40; ++i) {
        visual_sys.update(reg, 1.0F / 60.0F);
    }
    if (reg.get<f1_racer::RaceStateComponent>(state_e).fx_particles.empty() ||
        reg.get<f1_racer::RaceStateComponent>(state_e).visual_clock <= 0.0F) {
        return 111;
    }

    // One more hard wall hit pushes health to 0 -> explosion & DNF with world position.
    phys.hit_cooldown = 0.0F;
    phys.velocity = s0.normal * 180.0F;
    phys.forward_speed = 180.0F;
    reg.get<wope::components::TransformComponent>(car).position = {wall_pos.x, wall_pos.y, 0.0F};
    world.run_phase(wope::ecs::SystemPhase::Update, 1.0F / 60.0F);
    events.flush();

    if (!phys.destroyed || phys.health != 0.0F ||
        phys.explosion_timer < f1_racer::kExplosionDuration * 0.9F || !sfx.saw_explosion ||
        !sfx.explosion_has_pos) {
        return 112;
    }
    const auto& timing = reg.get<f1_racer::RacerTimingComponent>(car);
    if (!timing.dnf || timing.finished) {
        return 113;
    }

    // Dramatic explosion burst emits into fx_particles without evicting persistent skid marks.
    auto& st = reg.get<f1_racer::RaceStateComponent>(state_e);
    st.skids.clear();
    st.skids.emit(f1_racer::kTrackLayerGround,
                  wope::fx::Particle{.pos = {10.0F, 10.0F}, .life = 2.0F, .size = 2U});
    st.fx_particles.clear();
    visual_sys.update(reg, 1.0F / 60.0F);
    if (st.fx_particles.total_size() < 8U || st.skids.total_size() != 1U) {
        return 114;
    }

    // Verify DNF car sorts behind both finished and still-racing cars (never P1).
    const auto active_car = world.create_entity();
    reg.emplace<f1_racer::CarIdentityComponent>(
        active_car, f1_racer::CarIdentityComponent{.car_index = 1U, .livery_index = 1U});
    reg.emplace<f1_racer::RacerTimingComponent>(
        active_car, f1_racer::RacerTimingComponent{.race_progress = 10.0F});
    const auto fin_car = world.create_entity();
    reg.emplace<f1_racer::CarIdentityComponent>(
        fin_car, f1_racer::CarIdentityComponent{.car_index = 2U, .livery_index = 2U});
    reg.emplace<f1_racer::RacerTimingComponent>(
        fin_car, f1_racer::RacerTimingComponent{.finish_time = 40.0F, .finished = true});

    auto& race_state = reg.get<f1_racer::RaceStateComponent>(state_e);
    f1_racer::sort_race_standings(reg, race_state);
    if (race_state.standings[0] != 2U || race_state.standings[1] != 1U ||
        race_state.standings[2] != 0U || timing.position != 3U) {
        return 115;
    }

    // RaceTimingSystem must not advance lap/total race time on a DNF car.
    const wope::f32 dnf_lap_time = timing.current_lap_time;
    const wope::f32 dnf_total_time = timing.total_race_time;
    f1_racer::RaceTimingSystem timing_sys{&track, events, state_e};
    timing_sys.update(reg, 0.5F);
    if (timing.current_lap_time != dnf_lap_time || timing.total_race_time != dnf_total_time) {
        return 116;
    }

    // Verify save_state / load_state roundtrips damage/wreck fields and MP sets wreck banner.
    wope::ecs::World mp_world{};
    wope::EventBus mp_events{};
    auto& mp_reg = mp_world.registry();
    const auto mp_state_e = mp_world.create_entity();
    auto& mp_state = mp_reg.emplace<f1_racer::RaceStateComponent>(mp_state_e);
    mp_state.circuit_id = f1_racer::CircuitId::Monza;
    mp_state.phase = f1_racer::RacePhase::Racing;
    mp_state.is_multiplayer = true;
    mp_state.human_count = 2U;
    mp_state.local_car_index = 0U;
    std::array<entt::entity, f1_racer::kCarCount> mp_cars{};
    spawn_mp_cars(mp_world, track, mp_state, 2U, 0U, mp_cars);

    f1_racer::F1Simulation sim{mp_reg, mp_events};
    sim.reset(
        f1_racer::F1SimConfig{
            .circuit_id = f1_racer::CircuitId::Monza,
            .match_seed = 0xCAFEBABE00ULL,
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .total_laps = f1_racer::kTotalLaps,
        },
        &track, mp_state_e, mp_cars);

    auto& p0 = mp_reg.get<f1_racer::CarPhysicsComponent>(mp_cars[0]);
    p0.health = 18.5F;
    p0.hit_cooldown = 0.17F;
    p0.destroyed = true;
    p0.explosion_timer = 0.62F;
    mp_reg.get<f1_racer::RacerTimingComponent>(mp_cars[0]).dnf = true;

    std::vector<wope::u8> snap{};
    wope::net::ByteWriter writer{snap};
    sim.save_state(writer);
    const wope::u64 expected_hash = wope::net::compute_simulation_hash(sim);

    p0.health = 100.0F;
    p0.hit_cooldown = 0.0F;
    p0.destroyed = false;
    p0.explosion_timer = 0.0F;
    mp_reg.get<f1_racer::RacerTimingComponent>(mp_cars[0]).dnf = false;

    wope::net::ByteReader reader{snap};
    if (!sim.load_state(reader)) {
        return 117;
    }
    if (p0.health != 18.5F || p0.hit_cooldown != 0.17F || !p0.destroyed ||
        p0.explosion_timer != 0.62F ||
        !mp_reg.get<f1_racer::RacerTimingComponent>(mp_cars[0]).dnf ||
        mp_reg.get<f1_racer::RacerTimingComponent>(mp_cars[0]).finished ||
        wope::net::compute_simulation_hash(sim) != expected_hash) {
        return 118;
    }

    const std::array<wope::PlayerInputFrame, 2> empty_inputs{};
    sim.advance_tick_with_context(wope::net::TickContext{.tick = 0U}, empty_inputs);
    if (mp_state.player_banner_text != "ENGINE BLOWN! DNF" || mp_state.player_banner_timer <= 0.0F) {
        return 119;
    }
    return 0;
}

int test_world_effects() {
    // 1) Car sprite sheet contains 2 distinct tire animation frames per car.
    const auto car_rgba = f1_racer::build_car_sheet_rgba();
    bool tire_frames_differ = false;
    for (wope::u32 y = 0U; y < f1_racer::kCarSpriteSize && !tire_frames_differ; ++y) {
        for (wope::u32 x = 0U; x < f1_racer::kCarSpriteSize; ++x) {
            const wope::usize i0 =
                (static_cast<wope::usize>(y) * f1_racer::kCarSheetWidth + x) * 4U;
            const wope::usize i1 =
                (static_cast<wope::usize>(y + f1_racer::kCarSpriteSize) * f1_racer::kCarSheetWidth + x) * 4U;
            if (car_rgba[i0] != car_rgba[i1] || car_rgba[i0 + 1U] != car_rgba[i1 + 1U] ||
                car_rgba[i0 + 2U] != car_rgba[i1 + 2U]) {
                tire_frames_differ = true;
                break;
            }
        }
    }
    if (!tire_frames_differ) {
        return 120;
    }

    // 2) All 12 circuits across 3 cups populate destructible trackside props off the clean racing line.
    for (wope::u32 raw = 0U; raw < static_cast<wope::u32>(f1_racer::CircuitId::Count); ++raw) {
        const auto cid = static_cast<f1_racer::CircuitId>(raw);
        const auto tr = f1_racer::build_track(cid);
        if (tr.destructibles.size() < 12U) {
            return 121;
        }
        for (const auto& prop : tr.destructibles) {
            const auto surf = tr.sample_at(prop.pos, prop.layer).surface;
            if (surf == f1_racer::SurfaceType::Asphalt || surf == f1_racer::SurfaceType::Ice) {
                return 122;
            }
        }
    }

    // 3) Permanent skid marks, bird startle, and prop destruction (no lingering fire damage).
    struct PropSfxRec {
        bool saw_prop_break{false};
        void on_sfx(const f1_racer::SfxEvent& ev) {
            if (ev.id == f1_racer::SfxId::PropBreak) {
                saw_prop_break = true;
            }
        }
    };

    const auto track = f1_racer::build_track(f1_racer::CircuitId::Monza);
    wope::ecs::World world{};
    wope::EventBus events{};
    PropSfxRec rec{};
    events.dispatcher().sink<f1_racer::SfxEvent>().connect<&PropSfxRec::on_sfx>(&rec);
    auto& reg = world.registry();

    const auto state_e = world.create_entity();
    auto& state = reg.emplace<f1_racer::RaceStateComponent>(state_e);
    state.skids.emit(f1_racer::kTrackLayerGround,
                     wope::fx::Particle{.pos = {20.0F, 20.0F}, .life = 0.01F, .size = 2U});
    state.destructibles_broken.assign(track.destructibles.size(), 0U);

    world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &track, events);
    f1_racer::CarVisualSyncSystem visual_sys{state_e, entt::null};
    visual_sys.set_track(&track);

    const auto car = world.create_entity();
    const wope::Vec2 start_pos = track.destructibles[0].pos;
    reg.emplace<wope::components::TransformComponent>(
        car, wope::components::TransformComponent{.position = {start_pos.x, start_pos.y, 0.0F}});
    reg.emplace<wope::components::SpriteComponent>(car);
    reg.emplace<f1_racer::CarIdentityComponent>(
        car, f1_racer::CarIdentityComponent{.car_index = 0U, .livery_index = 0U, .is_player = true});
    reg.emplace<f1_racer::CarInputComponent>(car);
    reg.emplace<f1_racer::CarPhysicsComponent>(
        car, f1_racer::CarPhysicsComponent{.heading = 0.0F, .forward_speed = 90.0F, .health = 100.0F});

    // Advance visuals for 5 seconds -> permanent skid mark must remain and birds must seed.
    for (int i = 0; i < 60; ++i) {
        visual_sys.update(reg, 1.0F / 12.0F);
    }
    if (state.skids.total_size() != 1U || state.birds.size() < 12U) {
        return 122;
    }

    // Move car next to a perched bird and verify it startles into flight.
    bool saw_perched = false;
    wope::Vec2 bird_pos{};
    for (const auto& b : state.birds) {
        if (!b.crossing && b.state == f1_racer::BirdState::Perched) {
            saw_perched = true;
            bird_pos = b.pos;
            break;
        }
    }
    if (!saw_perched) {
        return 123;
    }
    reg.get<wope::components::TransformComponent>(car).position = {bird_pos.x, bird_pos.y, 0.0F};
    visual_sys.update(reg, 1.0F / 60.0F);
    bool startled = false;
    for (const auto& b : state.birds) {
        if (!b.crossing && b.state == f1_racer::BirdState::Flying) {
            startled = true;
            break;
        }
    }
    if (!startled) {
        return 124;
    }

    // Place car on destructible[0] -> prop breaks + debris emitted, car health stays intact.
    reg.get<wope::components::TransformComponent>(car).position = {start_pos.x, start_pos.y, 0.0F};
    state.fx_particles.clear();
    world.run_phase(wope::ecs::SystemPhase::Update, 0.25F);
    events.flush();
    if (state.destructibles_broken[0] != 1U || !rec.saw_prop_break ||
        state.fx_particles.total_size() < 6U ||
        reg.get<f1_racer::CarPhysicsComponent>(car).health != 100.0F) {
        return 125;
    }

    // 4) Snapshot roundtrip preserves destructibles_broken.
    wope::ecs::World mp_world{};
    wope::EventBus mp_events{};
    auto& mp_reg = mp_world.registry();
    const auto mp_state_e = mp_world.create_entity();
    auto& mp_state = mp_reg.emplace<f1_racer::RaceStateComponent>(mp_state_e);
    mp_state.circuit_id = f1_racer::CircuitId::Monza;
    mp_state.phase = f1_racer::RacePhase::Racing;
    mp_state.is_multiplayer = true;
    mp_state.human_count = 2U;
    mp_state.local_car_index = 0U;
    std::array<entt::entity, f1_racer::kCarCount> mp_cars{};
    spawn_mp_cars(mp_world, track, mp_state, 2U, 0U, mp_cars);
    f1_racer::F1Simulation sim{mp_reg, mp_events};
    sim.reset(
        f1_racer::F1SimConfig{
            .circuit_id = f1_racer::CircuitId::Monza,
            .match_seed = 0x12345600ULL,
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .total_laps = f1_racer::kTotalLaps,
        },
        &track, mp_state_e, mp_cars);
    mp_state.destructibles_broken.assign(track.destructibles.size(), 0U);
    mp_state.destructibles_broken[2] = 1U;

    std::vector<wope::u8> snap{};
    wope::net::ByteWriter writer{snap};
    sim.save_state(writer);
    const wope::u64 expected_hash = wope::net::compute_simulation_hash(sim);
    mp_state.destructibles_broken[2] = 0U;
    wope::net::ByteReader reader{snap};
    if (!sim.load_state(reader)) {
        return 126;
    }
    if (mp_state.destructibles_broken[2] != 1U ||
        wope::net::compute_simulation_hash(sim) != expected_hash) {
        return 127;
    }
    return 0;
}

int test_weather_system() {
    // 1) Random weather rotation covers Sunshine, Cloudy, and Rain without repeating back-to-back.
    wope::DeterministicRng rng{0x13572468ULL};
    std::array<wope::u32, 3> counts{0U, 0U, 0U};
    f1_racer::WeatherType prev = f1_racer::pick_random_weather(rng.next_u32(), false);
    ++counts[static_cast<wope::usize>(prev)];
    for (int i = 0; i < 60; ++i) {
        const f1_racer::WeatherType next =
            f1_racer::pick_random_weather(rng.next_u32(), true, prev);
        if (next == prev ||
            static_cast<wope::u8>(next) >= static_cast<wope::u8>(f1_racer::WeatherType::Count)) {
            return 130;
        }
        ++counts[static_cast<wope::usize>(next)];
        prev = next;
    }
    if (counts[0] == 0U || counts[1] == 0U || counts[2] == 0U) {
        return 131;
    }

    // Match seed weather decoding is deterministic and spans all 3 weathers.
    std::array<wope::u32, 3> seed_counts{0U, 0U, 0U};
    for (wope::u64 s = 1U; s <= 40U; ++s) {
        const wope::u64 encoded = f1_racer::encode_match_seed(f1_racer::CircuitId::Monza, s << 8U);
        const f1_racer::WeatherType w0 = f1_racer::decode_match_weather(encoded);
        const f1_racer::WeatherType w1 = f1_racer::decode_match_weather(encoded);
        if (w0 != w1) {
            return 132;
        }
        ++seed_counts[static_cast<wope::usize>(w0)];
    }
    if (seed_counts[0] == 0U || seed_counts[1] == 0U || seed_counts[2] == 0U) {
        return 133;
    }

    // 2) Physics differences across Sunshine, Cloudy, and Rain.
    auto run_weather_phys = [](f1_racer::CircuitId cid, f1_racer::WeatherType weather,
                               wope::f32 init_speed, wope::f32 init_ers,
                               const f1_racer::CarInputComponent& input, int ticks,
                               bool* out_saw_spray = nullptr) -> f1_racer::CarPhysicsComponent {
        struct SprayRec {
            bool saw{false};
            void on_sfx(const f1_racer::SfxEvent& ev) {
                if (ev.id == f1_racer::SfxId::WaterSpray) {
                    saw = true;
                }
            }
        };
        const auto track = f1_racer::build_track(cid);
        wope::ecs::World world{};
        wope::EventBus events{};
        SprayRec rec{};
        events.dispatcher().sink<f1_racer::SfxEvent>().connect<&SprayRec::on_sfx>(&rec);
        auto& reg = world.registry();
        const auto state_e = world.create_entity();
        reg.emplace<f1_racer::RaceStateComponent>(state_e).weather = weather;
        world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &track,
                                                     events);

        const auto s0 = track.sample_at_distance(0.0F);
        const auto car = world.create_entity();
        reg.emplace<wope::components::TransformComponent>(
            car, wope::components::TransformComponent{.position = {s0.pos.x, s0.pos.y, 0.0F}});
        reg.emplace<f1_racer::CarIdentityComponent>(
            car,
            f1_racer::CarIdentityComponent{.car_index = 0U, .livery_index = 0U, .is_player = true});
        reg.emplace<f1_racer::CarInputComponent>(car, input);
        reg.emplace<f1_racer::CarPhysicsComponent>(
            car, f1_racer::CarPhysicsComponent{
                     .heading = std::atan2(s0.tangent.y, s0.tangent.x),
                     .velocity = s0.tangent * init_speed,
                     .forward_speed = init_speed,
                     .ers_energy = init_ers,
                 });

        constexpr wope::f32 kDt = 1.0F / 60.0F;
        for (int i = 0; i < ticks; ++i) {
            world.run_phase(wope::ecs::SystemPhase::Update, kDt);
            events.flush();
        }
        if (out_saw_spray != nullptr) {
            *out_saw_spray = rec.saw;
        }
        return reg.get<f1_racer::CarPhysicsComponent>(car);
    };

    // Cornering grip: Rain is substantially slipperier than Cloudy and Sunshine, emitting WaterSpray SFX.
    const f1_racer::CarInputComponent turn_in{
        .throttle = 0.6F, .brake = 0.0F, .steer = 1.0F, .ers = false};
    const auto sun_turn =
        run_weather_phys(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine, 150.0F, 1.0F,
                         turn_in, 18);
    const auto cld_turn =
        run_weather_phys(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Cloudy, 150.0F, 1.0F,
                         turn_in, 18);
    bool saw_water_spray_sfx = false;
    const auto rain_turn =
        run_weather_phys(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Rain, 150.0F, 1.0F,
                         turn_in, 18, &saw_water_spray_sfx);
    if (std::abs(cld_turn.lateral_speed) <= std::abs(sun_turn.lateral_speed) ||
        std::abs(rain_turn.lateral_speed) <= std::abs(cld_turn.lateral_speed) * 1.4F ||
        !rain_turn.drifting || !saw_water_spray_sfx) {
        std::fprintf(stderr,
                     "Weather corner slip mismatch: sun=%.2f cld=%.2f rain=%.2f drift=%d sfx=%d\n",
                     sun_turn.lateral_speed, cld_turn.lateral_speed, rain_turn.lateral_speed,
                     rain_turn.drifting ? 1 : 0, saw_water_spray_sfx ? 1 : 0);
        return 134;
    }

    // Braking: Rain retains more speed over the same braking window than Sunshine.
    const f1_racer::CarInputComponent brake_in{
        .throttle = 0.0F, .brake = 1.0F, .steer = 0.0F, .ers = false};
    const auto sun_brake =
        run_weather_phys(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine, 150.0F, 0.2F,
                         brake_in, 20);
    const auto rain_brake =
        run_weather_phys(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Rain, 150.0F, 0.2F,
                         brake_in, 20);
    if (rain_brake.forward_speed <= sun_brake.forward_speed + 12.0F) {
        return 135;
    }

    // ERS cooling: Cloudy recharges faster & drains slower than hot Sunshine.
    const auto cld_recharge =
        run_weather_phys(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Cloudy, 150.0F, 0.2F,
                         brake_in, 20);
    if (cld_recharge.ers_energy <= sun_brake.ers_energy + 0.02F) {
        return 136;
    }
    const f1_racer::CarInputComponent ers_in{
        .throttle = 1.0F, .brake = 0.0F, .steer = 0.0F, .ers = true};
    const auto sun_ers =
        run_weather_phys(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine, 120.0F, 1.0F,
                         ers_in, 40);
    const auto cld_ers =
        run_weather_phys(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Cloudy, 120.0F, 1.0F,
                         ers_in, 40);
    if (cld_ers.ers_energy <= sun_ers.ers_energy + 0.03F) {
        return 137;
    }

    // Arctic + Rain is even slipperier than Arctic + Sunshine.
    const auto arctic_sun =
        run_weather_phys(f1_racer::CircuitId::Arctic, f1_racer::WeatherType::Sunshine, 140.0F, 1.0F,
                         turn_in, 18);
    const auto arctic_rain =
        run_weather_phys(f1_racer::CircuitId::Arctic, f1_racer::WeatherType::Rain, 140.0F, 1.0F,
                         turn_in, 18);
    if (std::abs(arctic_rain.lateral_speed) <= std::abs(arctic_sun.lateral_speed)) {
        return 138;
    }

    // 3) Weather-tinted track textures are valid opaque buffers and visibly distinct across weathers.
    const auto monza = f1_racer::build_track(f1_racer::CircuitId::Monza);
    const auto tex_sun = f1_racer::build_track_texture_rgba(monza, f1_racer::WeatherType::Sunshine);
    const auto tex_cld = f1_racer::build_track_texture_rgba(monza, f1_racer::WeatherType::Cloudy);
    const auto tex_rain = f1_racer::build_track_texture_rgba(monza, f1_racer::WeatherType::Rain);
    if (tex_sun.size() != tex_cld.size() || tex_sun.size() != tex_rain.size() ||
        tex_sun == tex_cld || tex_sun == tex_rain || tex_cld == tex_rain) {
        return 139;
    }

    // 4) Visual sync: Rain emits roostertail water spray for straight driving and shelters birds.
    auto check_visuals = [&](f1_racer::WeatherType weather, wope::usize& out_fx,
                             wope::usize& out_birds) {
        wope::ecs::World w{};
        auto& r = w.registry();
        const auto se = w.create_entity();
        r.emplace<f1_racer::RaceStateComponent>(se).weather = weather;
        f1_racer::CarVisualSyncSystem vis{se, entt::null};
        vis.set_track(&monza);
        const auto s0 = monza.sample_at_distance(0.0F);
        const auto c = w.create_entity();
        r.emplace<wope::components::TransformComponent>(
            c, wope::components::TransformComponent{.position = {s0.pos.x, s0.pos.y, 0.0F}});
        r.emplace<wope::components::SpriteComponent>(c);
        r.emplace<f1_racer::CarIdentityComponent>(
            c, f1_racer::CarIdentityComponent{.car_index = 0U, .livery_index = 0U, .is_player = true});
        r.emplace<f1_racer::CarPhysicsComponent>(
            c, f1_racer::CarPhysicsComponent{.heading = 0.0F,
                                             .forward_speed = 145.0F,
                                             .surface = f1_racer::SurfaceType::Asphalt,
                                             .drifting = false,
                                             .health = 100.0F});
        for (int i = 0; i < 12; ++i) {
            vis.update(r, 1.0F / 60.0F);
        }
        const auto& st = r.get<f1_racer::RaceStateComponent>(se);
        out_fx = st.fx_particles.total_size();
        out_birds = st.birds.size();
    };
    wope::usize sun_fx = 0U, sun_birds = 0U;
    wope::usize cld_fx = 0U, cld_birds = 0U;
    wope::usize rain_fx = 0U, rain_birds = 0U;
    check_visuals(f1_racer::WeatherType::Sunshine, sun_fx, sun_birds);
    check_visuals(f1_racer::WeatherType::Cloudy, cld_fx, cld_birds);
    check_visuals(f1_racer::WeatherType::Rain, rain_fx, rain_birds);
    if (sun_fx != 0U || rain_fx < 10U || sun_birds < 12U || cld_birds == 0U ||
        cld_birds >= sun_birds || rain_birds != 0U) {
        std::fprintf(stderr,
                     "Weather visual mismatch: fx(sun=%zu rain=%zu) birds(sun=%zu cld=%zu rain=%zu)\n",
                     sun_fx, rain_fx, sun_birds, cld_birds, rain_birds);
        return 140;
    }

    // 5) Full 3-lap AI races finish cleanly under Cloudy & Rain across all 3 cups.
    const std::array<std::pair<f1_racer::CircuitId, f1_racer::WeatherType>, 8> weather_races = {{
        {f1_racer::CircuitId::Monza, f1_racer::WeatherType::Rain},
        {f1_racer::CircuitId::Monaco, f1_racer::WeatherType::Rain},
        {f1_racer::CircuitId::Suzuka, f1_racer::WeatherType::Cloudy},
        {f1_racer::CircuitId::Arctic, f1_racer::WeatherType::Rain},
        {f1_racer::CircuitId::Islands, f1_racer::WeatherType::Rain},
        {f1_racer::CircuitId::Mountains, f1_racer::WeatherType::Rain},
        {f1_racer::CircuitId::Volcano, f1_racer::WeatherType::Cloudy},
        {f1_racer::CircuitId::Galaxy, f1_racer::WeatherType::Rain},
    }};
    for (const auto& [cid, weather] : weather_races) {
        const auto track = f1_racer::build_track(cid);
        wope::ecs::World w{};
        wope::EventBus ev{};
        auto& r = w.registry();
        const auto se = w.create_entity();
        r.emplace<f1_racer::RaceStateComponent>(se).weather = weather;
        w.add_system<f1_racer::AIRacerSystem>(wope::ecs::SystemPhase::Update, &track);
        w.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &track, ev);
        w.add_system<f1_racer::RaceTimingSystem>(wope::ecs::SystemPhase::Update, &track, ev, se);

        std::array<entt::entity, f1_racer::kCarCount> cars{};
        spawn_cars(w, track, true, cars);
        for (wope::u32 tick = 0U; tick < 15000U; ++tick) {
            w.run_phase(wope::ecs::SystemPhase::Update, 1.0F / 60.0F);
            ev.flush();
            bool all_done = true;
            for (auto c : cars) {
                if (!r.get<f1_racer::RacerTimingComponent>(c).finished) {
                    all_done = false;
                    break;
                }
            }
            if (all_done) {
                break;
            }
        }
        for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
            const auto& t = r.get<f1_racer::RacerTimingComponent>(cars[i]);
            if (!t.finished || t.dnf || t.laps_completed != f1_racer::kTotalLaps) {
                std::fprintf(stderr,
                             "Weather AI race failed: circuit=%s weather=%u car=%u finished=%d dnf=%d laps=%u\n",
                             track.short_name, static_cast<unsigned>(weather), i,
                             t.finished ? 1 : 0, t.dnf ? 1 : 0, t.laps_completed);
                return 141;
            }
        }
    }

    // 6) Snapshot roundtrip preserves RaceStateComponent::weather deterministically.
    wope::ecs::World mp_world{};
    wope::EventBus mp_events{};
    auto& mp_reg = mp_world.registry();
    const auto mp_state_e = mp_world.create_entity();
    auto& mp_state = mp_reg.emplace<f1_racer::RaceStateComponent>(mp_state_e);
    mp_state.circuit_id = f1_racer::CircuitId::Monza;
    mp_state.weather = f1_racer::WeatherType::Rain;
    mp_state.phase = f1_racer::RacePhase::Racing;
    mp_state.is_multiplayer = true;
    mp_state.human_count = 2U;
    mp_state.local_car_index = 0U;
    std::array<entt::entity, f1_racer::kCarCount> mp_cars{};
    spawn_mp_cars(mp_world, monza, mp_state, 2U, 0U, mp_cars);
    f1_racer::F1Simulation sim{mp_reg, mp_events};
    sim.reset(
        f1_racer::F1SimConfig{
            .circuit_id = f1_racer::CircuitId::Monza,
            .match_seed = 0x55AA1200ULL,
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .total_laps = f1_racer::kTotalLaps,
        },
        &monza, mp_state_e, mp_cars);
    std::vector<wope::u8> snap{};
    wope::net::ByteWriter writer{snap};
    sim.save_state(writer);
    const wope::u64 expected_hash = wope::net::compute_simulation_hash(sim);
    mp_state.weather = f1_racer::WeatherType::Sunshine;
    wope::net::ByteReader reader{snap};
    if (!sim.load_state(reader) || mp_state.weather != f1_racer::WeatherType::Rain ||
        wope::net::compute_simulation_hash(sim) != expected_hash) {
        return 142;
    }

    // Corrupt weather byte in snapshot must be rejected cleanly by load_state.
    std::vector<wope::u8> bad_snap = snap;
    if (bad_snap.size() < 2U) {
        return 143;
    }
    bad_snap[1] = static_cast<wope::u8>(f1_racer::WeatherType::Count);
    wope::net::ByteReader bad_reader{bad_snap};
    if (sim.load_state(bad_reader)) {
        return 144;
    }

    // 7) Cutout-dithered cloud shadow texture adheres strictly to Cutout alpha (0 or 255).
    const auto cloud_rgba = f1_racer::build_cloud_shadow_rgba();
    const wope::usize expected_cloud_bytes =
        static_cast<wope::usize>(f1_racer::kCloudShadowWidth) *
        static_cast<wope::usize>(f1_racer::kCloudShadowHeight) * 4U;
    if (cloud_rgba.size() != expected_cloud_bytes) {
        return 145;
    }
    bool cloud_has_transparent = false;
    bool cloud_has_opaque = false;
    for (wope::usize i = 3U; i < cloud_rgba.size(); i += 4U) {
        if (cloud_rgba[i] == 0U) {
            cloud_has_transparent = true;
        } else if (cloud_rgba[i] == 255U) {
            cloud_has_opaque = true;
        } else {
            return 146;  // Cutout-only transparency violated.
        }
    }
    if (!cloud_has_transparent || !cloud_has_opaque) {
        return 147;
    }

    // 8) Multi-peer GGPO rollback race under Rain produces zero desyncs & identical final hashes.
    {
        constexpr wope::u32 kRainPeers = 2U;
        constexpr wope::u32 kRainTicks = 360U;
        const std::array<wope::net::PeerId, kRainPeers> pids = {100U, 200U};
        wope::net::LoopbackNetwork net{wope::net::SimulatedLinkConfig{
            .base_latency_ms = 55U,
            .jitter_ms = 18U,
            .packet_loss_rate = 0.10F,
            .rng_seed = 0x7A12026ULL,
        }};
        wope::net::RollbackConfig base_cfg{};
        base_cfg.player_count = kRainPeers;
        base_cfg.player_peers = {100U, 200U};
        base_cfg.host_peer = 100U;
        base_cfg.input_delay = 2U;
        base_cfg.max_rollback_frames = 12U;
        base_cfg.checksum_interval = 30U;

        struct RainRig {
            wope::ecs::World world{};
            wope::EventBus events{};
            entt::entity state_e{entt::null};
            std::array<entt::entity, f1_racer::kCarCount> cars{
                entt::null, entt::null, entt::null, entt::null, entt::null, entt::null};
            std::unique_ptr<wope::net::LoopbackTransport> tp{};
            std::unique_ptr<f1_racer::F1Simulation> sim{};
            std::unique_ptr<wope::net::RollbackSession> rb{};
        };
        std::array<std::unique_ptr<RainRig>, kRainPeers> rigs{};
        for (wope::u32 p = 0U; p < kRainPeers; ++p) {
            auto rig = std::make_unique<RainRig>();
            rig->state_e = rig->world.create_entity();
            auto& st = rig->world.registry().emplace<f1_racer::RaceStateComponent>(rig->state_e);
            st.circuit_id = f1_racer::CircuitId::Monza;
            st.weather = f1_racer::WeatherType::Rain;
            st.phase = f1_racer::RacePhase::GridCountdown;
            st.is_multiplayer = true;
            st.human_count = kRainPeers;
            st.local_car_index = p;
            st.rng = wope::DeterministicRng{0x99887766ULL};
            spawn_mp_cars(rig->world, monza, st, kRainPeers, p, rig->cars);
            rig->tp = std::make_unique<wope::net::LoopbackTransport>(net, pids[p]);
            rig->sim = std::make_unique<f1_racer::F1Simulation>(rig->world.registry(), rig->events);
            rig->sim->reset(
                f1_racer::F1SimConfig{
                    .circuit_id = f1_racer::CircuitId::Monza,
                    .match_seed = 0x99887700ULL,
                    .is_multiplayer = true,
                    .human_count = kRainPeers,
                    .local_player_slot = p,
                    .total_laps = f1_racer::kTotalLaps,
                },
                &monza, rig->state_e, rig->cars);
            wope::net::RollbackConfig cfg = base_cfg;
            cfg.local_player_index = p;
            rig->rb = std::make_unique<wope::net::RollbackSession>(*rig->sim, *rig->tp, cfg);
            rigs[p] = std::move(rig);
        }

        for (wope::u32 iter = 0U; iter < 1600U; ++iter) {
            net.advance_time_ms(16U);
            bool done = true;
            for (wope::u32 p = 0U; p < kRainPeers; ++p) {
                const wope::u32 cur = rigs[p]->rb->stats().current_tick;
                if (cur < kRainTicks) {
                    done = false;
                    (void)rigs[p]->rb->advance_frame(make_test_driver_input(p, cur));
                } else {
                    rigs[p]->rb->poll_network();
                }
            }
            if (done) {
                break;
            }
        }
        for (wope::u32 flush = 0U; flush < 30U; ++flush) {
            net.advance_time_ms(16U);
            for (wope::u32 p = 0U; p < kRainPeers; ++p) {
                rigs[p]->rb->poll_network();
            }
        }
        const wope::u32 rb_sum =
            rigs[0]->rb->stats().rollback_count + rigs[1]->rb->stats().rollback_count;
        if (rigs[0]->rb->stats().current_tick != kRainTicks ||
            rigs[1]->rb->stats().current_tick != kRainTicks ||
            rigs[0]->rb->stats().desync_count != 0U ||
            rigs[1]->rb->stats().desync_count != 0U || rb_sum == 0U) {
            return 148;
        }
        if (wope::net::compute_simulation_hash(*rigs[0]->sim) !=
            wope::net::compute_simulation_hash(*rigs[1]->sim)) {
            return 149;
        }
    }

    // 9) OnlineController::seed_match_rng changes auto-generated match seeds for web drawer starts.
    {
        auto start_with_rng_seed = [&](wope::u64 rng_seed) -> wope::u64 {
            wope::net::WebTransport tp{10U};
            wope::net::OnlineController ctrl{
                tp, sim, wope::net::SessionConfig{.max_players = f1_racer::kCarCount}};
            ctrl.seed_match_rng(rng_seed);
            if (!ctrl.host_room("RAIN", 0U, 0U)) {
                return 0ULL;
            }
            ctrl.set_local_ready(true);
            (void)ctrl.start_match(0ULL);
            return ctrl.session() != nullptr ? ctrl.session()->match_seed() : 0ULL;
        };
        const wope::u64 seed_a = start_with_rng_seed(0x1111222233334444ULL);
        const wope::u64 seed_b = start_with_rng_seed(0x9999AAAABBBBCCCCULL);
        if (seed_a == 0ULL || seed_b == 0ULL || seed_a == seed_b) {
            return 150;
        }
    }

    return 0;
}

int test_cups_and_islands_bridges() {
    // 1) Verify 3 Cups x 4 Maps = 12 unique circuits covering every CircuitId cleanly.
    std::array<bool, static_cast<wope::usize>(f1_racer::CircuitId::Count)> seen{};
    if (f1_racer::kCupCount != 3U || f1_racer::kTracksPerCup != 4U ||
        static_cast<wope::u32>(f1_racer::CircuitId::Count) != 12U) {
        return 160;
    }
    for (wope::u32 c = 0U; c < f1_racer::kCupCount; ++c) {
        const auto cup = static_cast<f1_racer::CupId>(c);
        const auto info = f1_racer::get_cup_info(cup);
        if (info.id != cup || info.name == nullptr || info.short_name == nullptr) {
            return 161;
        }
        for (wope::u32 s = 0U; s < f1_racer::kTracksPerCup; ++s) {
            const f1_racer::CircuitId cid = info.circuits[s];
            const auto idx = static_cast<wope::usize>(cid);
            if (idx >= seen.size() || seen[idx]) {
                return 162;
            }
            seen[idx] = true;
            if (f1_racer::cup_of_circuit(cid) != cup || f1_racer::circuit_slot_in_cup(cid) != s ||
                f1_racer::circuit_for_cup_slot(cup, s) != cid) {
                return 163;
            }
        }
    }
    for (bool ok : seen) {
        if (!ok) {
            return 164;
        }
    }

    // 2) Verify Archipelago Islands has 4 islands, genuine bridges over water, and pylons.
    const auto islands = f1_racer::build_track(f1_racer::CircuitId::Islands);
    if (islands.land_zones.size() != 4U || islands.palette.theme != f1_racer::TrackTheme::Islands) {
        return 165;
    }
    wope::u32 bridge_samples = 0U;
    wope::u32 land_samples = 0U;
    wope::u32 bridge_transitions = 0U;
    const wope::usize n = islands.samples.size();
    for (wope::usize i = 0U; i < n; ++i) {
        if (islands.samples[i].is_bridge) {
            ++bridge_samples;
        } else {
            ++land_samples;
        }
        if (islands.samples[i].is_bridge != islands.samples[(i + 1U) % n].is_bridge) {
            ++bridge_transitions;
        }
    }
    if (bridge_samples < 40U || land_samples < 80U || bridge_transitions < 8U) {
        std::fprintf(stderr, "Islands bridge check failed: bridge=%u land=%u transitions=%u\n",
                     bridge_samples, land_samples, bridge_transitions);
        return 166;
    }
    for (wope::u32 slot = 0U; slot < f1_racer::kCarCount; ++slot) {
        const auto q = islands.sample_at(islands.grid_slots[slot].pos);
        if (q.on_bridge || q.surface != f1_racer::SurfaceType::Asphalt) {
            return 167;
        }
    }
    wope::u32 pylon_count = 0U;
    for (const auto& prop : islands.props) {
        if (prop.kind == f1_racer::kPropBridgePylon) {
            ++pylon_count;
        }
    }
    if (pylon_count < 8U) {
        return 168;
    }

    // 3) Verify 4-race Cup Championship points, fastest lap bonus, DNF exclusion, & completion.
    f1_racer::CupChampionshipState cup{};
    cup.start(f1_racer::CupId::Horizon);
    if (!cup.active || cup.completed || cup.current_circuit() != f1_racer::CircuitId::Beach) {
        return 169;
    }
    const std::array<wope::u32, f1_racer::kCarCount> order_r1{{3U, 0U, 1U, 2U, 4U, 5U}};
    const std::array<bool, f1_racer::kCarCount> fin_r1{{true, true, true, true, true, false}};
    cup.record_race(order_r1, fin_r1, 3U);
    // Car 3 won (10 pts) + fastest lap (+1) = 11 pts; Car 5 DNF = 0 pts.
    if (cup.total_points[3] != 11U || cup.total_points[0] != 6U || cup.total_points[5] != 0U ||
        cup.wins[3] != 1U || cup.fastest_laps[3] != 1U || cup.standings[0] != 3U || cup.completed) {
        return 170;
    }
    // Duplicate recording for the same race must be ignored.
    cup.record_race(order_r1, fin_r1, 3U);
    if (cup.total_points[3] != 11U) {
        return 171;
    }
    for (wope::u32 r = 1U; r < f1_racer::kTracksPerCup; ++r) {
        cup.race_index = r;
        cup.race_recorded = false;
        const std::array<wope::u32, f1_racer::kCarCount> ord{{0U, 3U, 1U, 2U, 4U, 5U}};
        const std::array<bool, f1_racer::kCarCount> fin{{true, true, true, true, true, true}};
        cup.record_race(ord, fin, 0U);
    }
    // Car 0 won 3 races with FL (6 + 3*11 = 39); Car 3 had 11 + 3*6 = 29.
    if (!cup.completed || cup.standings[0] != 0U || cup.total_points[0] != 39U ||
        cup.total_points[3] != 29U || cup.wins[0] != 3U) {
        return 172;
    }

    // 4) Verify perched ground birds on Islands never re-perch over water or bridges.
    {
        wope::ecs::World bird_world{};
        auto& breg = bird_world.registry();
        const auto bstate_e = bird_world.create_entity();
        auto& bstate = breg.emplace<f1_racer::RaceStateComponent>(bstate_e);
        bstate.weather = f1_racer::WeatherType::Sunshine;
        f1_racer::CarVisualSyncSystem vis{bstate_e, entt::null};
        vis.set_track(&islands);
        vis.update(breg, 1.0F / 60.0F);
        for (auto& bird : bstate.birds) {
            if (!bird.crossing) {
                bird.state = f1_racer::BirdState::Flying;
                bird.pos = {-80.0F, -80.0F};
                bird.vel = {-40.0F, -40.0F};
            }
        }
        vis.update(breg, 1.0F / 60.0F);
        for (const auto& bird : bstate.birds) {
            if (bird.state == f1_racer::BirdState::Perched) {
                if (islands.land_signed_distance(bird.pos) > -2.0F) {
                    return 173;
                }
            }
        }
    }

    return 0;
}

int test_overpass_bridge_layers() {
    // 1) Verify Suzuka (Classic), Islands (Horizon), and Clouds (Extreme) all have overpasses
    //    with genuine over/under self-crossings, valid Layer 1 barrier SDFs, and ground grid slots.
    const std::array<f1_racer::CircuitId, 3> overpass_circuits = {
        f1_racer::CircuitId::Suzuka,
        f1_racer::CircuitId::Islands,
        f1_racer::CircuitId::Clouds,
    };
    const auto monza = f1_racer::build_track(f1_racer::CircuitId::Monza);
    if (monza.has_overpass || !monza.overpass_grid.empty()) {
        return 180;
    }

    for (const auto cid : overpass_circuits) {
        const auto tr = f1_racer::build_track(cid);
        if (!tr.has_overpass || tr.overpass_grid.size() !=
                                    static_cast<wope::usize>(f1_racer::kGridWidth) *
                                        f1_racer::kGridHeight ||
            tr.overpass_barrier_sdf.quantized_values().size() !=
                static_cast<wope::usize>(f1_racer::kGridWidth) * f1_racer::kGridHeight) {
            std::fprintf(stderr, "Overpass track %s missing overpass grid/SDF\n", tr.short_name);
            return 181;
        }

        const wope::usize n = tr.samples.size();
        wope::u32 g_count = 0U;
        wope::u32 o_count = 0U;
        wope::f32 min_cross_dist = 1.0e9F;
        for (wope::usize i = 0U; i < n; ++i) {
            if (tr.samples[i].layer == f1_racer::kTrackLayerOverpass) {
                ++o_count;
            } else {
                ++g_count;
            }
            for (wope::usize j = i + 24U; j < n; ++j) {
                if (tr.samples[i].layer == tr.samples[j].layer) {
                    continue;
                }
                const wope::usize wrap_d = std::min(j - i, n - (j - i));
                if (wrap_d < 24U) {
                    continue;
                }
                min_cross_dist =
                    std::min(min_cross_dist, wope::distance(tr.samples[i].pos, tr.samples[j].pos));
            }
        }
        if (g_count < 80U || o_count < 24U || min_cross_dist > 10.0F) {
            std::fprintf(stderr,
                         "Overpass track %s crossing check failed: g=%u o=%u min_cross=%.2f\n",
                         tr.short_name, g_count, o_count, min_cross_dist);
            return 182;
        }

        // Verify Layer 1 overpass barrier SDF has zero invisible walls and valid inward normals.
        constexpr wope::i32 kSearchR = 5;
        constexpr wope::f32 kCellF = static_cast<wope::f32>(f1_racer::kGridCellSize);
        for (wope::u32 gy = 6U; gy + 6U < f1_racer::kGridHeight; gy += 3U) {
            for (wope::u32 gx = 6U; gx + 6U < f1_racer::kGridWidth; gx += 3U) {
                const wope::Vec2 p{(static_cast<wope::f32>(gx) + 0.5F) * kCellF,
                                   (static_cast<wope::f32>(gy) + 0.5F) * kCellF};
                const auto bq = tr.sample_barrier(p, f1_racer::kTrackLayerOverpass);
                if (bq.signed_distance < 5.5F || bq.signed_distance > 6.5F) {
                    continue;
                }
                wope::f32 min_b_sq = 1.0e9F;
                for (wope::i32 dy = -kSearchR; dy <= kSearchR; ++dy) {
                    for (wope::i32 dx = -kSearchR; dx <= kSearchR; ++dx) {
                        const wope::u32 nx =
                            static_cast<wope::u32>(static_cast<wope::i32>(gx) + dx);
                        const wope::u32 ny =
                            static_cast<wope::u32>(static_cast<wope::i32>(gy) + dy);
                        const auto& nc = tr.overpass_grid[ny * f1_racer::kGridWidth + nx];
                        const wope::f32 nad =
                            std::abs(static_cast<wope::f32>(nc.signed_offset_q) / 16.0F);
                        if (nad >= tr.corridor_half_width) {
                            const wope::Vec2 bp{(static_cast<wope::f32>(nx) + 0.5F) * kCellF,
                                                (static_cast<wope::f32>(ny) + 0.5F) * kCellF};
                            min_b_sq = std::min(min_b_sq, wope::distance_sq(p, bp));
                        }
                    }
                }
                if (std::sqrt(min_b_sq) > 8.5F) {
                    std::fprintf(stderr, "Invisible wall on %s Layer 1 at (%.0f,%.0f)\n",
                                 tr.short_name, p.x, p.y);
                    return 183;
                }
                const auto stepped =
                    tr.sample_barrier(p + bq.inward_normal * 2.0F, f1_racer::kTrackLayerOverpass);
                if (stepped.signed_distance <= bq.signed_distance) {
                    std::fprintf(stderr, "Bad inward normal on %s Layer 1 at (%.0f,%.0f)\n",
                                 tr.short_name, p.x, p.y);
                    return 184;
                }
            }
        }
    }

    // 2) Verify crossing isolation on Suzuka: same (x, y) on Layer 0 vs Layer 1 yields distinct
    //    spline_s/tangents, zero car-to-car collision, and zero cross-layer slipstream.
    const auto suzuka = f1_racer::build_track(f1_racer::CircuitId::Suzuka);
    const wope::usize sn = suzuka.samples.size();
    wope::usize cross_g = 0U;
    wope::usize cross_o = 0U;
    wope::f32 best_cross_d = 1.0e9F;
    for (wope::usize i = 0U; i < sn; ++i) {
        if (suzuka.samples[i].layer != f1_racer::kTrackLayerGround) {
            continue;
        }
        for (wope::usize j = 0U; j < sn; ++j) {
            if (suzuka.samples[j].layer != f1_racer::kTrackLayerOverpass) {
                continue;
            }
            const wope::f32 d = wope::distance(suzuka.samples[i].pos, suzuka.samples[j].pos);
            if (d < best_cross_d) {
                best_cross_d = d;
                cross_g = i;
                cross_o = j;
            }
        }
    }
    const wope::Vec2 cross_pos =
        wope::lerp(suzuka.samples[cross_g].pos, suzuka.samples[cross_o].pos, 0.5F);
    const auto qg = suzuka.sample_at(cross_pos, f1_racer::kTrackLayerGround);
    const auto qo = suzuka.sample_at(cross_pos, f1_racer::kTrackLayerOverpass);
    const wope::f32 s_gap = std::abs(qg.spline_s - qo.spline_s);
    const wope::f32 s_wrap = std::min(s_gap, suzuka.total_length - s_gap);
    if (s_wrap < 180.0F || std::abs(wope::dot(qg.tangent, qo.tangent)) > 0.85F) {
        std::fprintf(stderr, "Suzuka crossing query mismatch: s_wrap=%.1f dot=%.2f\n", s_wrap,
                     wope::dot(qg.tangent, qo.tangent));
        return 185;
    }

    {
        wope::ecs::World world{};
        wope::EventBus events{};
        wope::u32 collision_sfx_count = 0U;
        struct SfxCounter {
            wope::u32* count;
            void on_sfx(const f1_racer::SfxEvent& ev) {
                if (ev.id == f1_racer::SfxId::Collision) {
                    ++(*count);
                }
            }
        } counter{&collision_sfx_count};
        events.dispatcher().sink<f1_racer::SfxEvent>().connect<&SfxCounter::on_sfx>(&counter);

        auto& reg = world.registry();
        world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &suzuka,
                                                     events);

        const auto car_g = world.create_entity();
        reg.emplace<wope::components::TransformComponent>(
            car_g, wope::components::TransformComponent{.position = {cross_pos.x, cross_pos.y, 0.0F}});
        reg.emplace<f1_racer::CarIdentityComponent>(car_g, f1_racer::CarIdentityComponent{.car_index = 0U});
        reg.emplace<f1_racer::CarInputComponent>(car_g, f1_racer::CarInputComponent{.throttle = 1.0F});
        reg.emplace<f1_racer::CarPhysicsComponent>(
            car_g, f1_racer::CarPhysicsComponent{
                       .heading = std::atan2(qg.tangent.y, qg.tangent.x),
                       .velocity = qg.tangent * 90.0F,
                       .forward_speed = 90.0F,
                       .layer = f1_racer::kTrackLayerGround,
                   });

        const auto car_o = world.create_entity();
        reg.emplace<wope::components::TransformComponent>(
            car_o, wope::components::TransformComponent{.position = {cross_pos.x, cross_pos.y, 0.0F}});
        reg.emplace<f1_racer::CarIdentityComponent>(car_o, f1_racer::CarIdentityComponent{.car_index = 1U});
        reg.emplace<f1_racer::CarInputComponent>(car_o, f1_racer::CarInputComponent{.throttle = 1.0F});
        reg.emplace<f1_racer::CarPhysicsComponent>(
            car_o, f1_racer::CarPhysicsComponent{
                       .heading = std::atan2(qo.tangent.y, qo.tangent.x),
                       .velocity = qo.tangent * 90.0F,
                       .forward_speed = 90.0F,
                       .layer = f1_racer::kTrackLayerOverpass,
                   });

        for (int step = 0; step < 5; ++step) {
            world.run_phase(wope::ecs::SystemPhase::Update, 1.0F / 60.0F);
            events.flush();
        }
        const auto& pg = reg.get<f1_racer::CarPhysicsComponent>(car_g);
        const auto& po = reg.get<f1_racer::CarPhysicsComponent>(car_o);
        if (collision_sfx_count != 0U || pg.health < pg.max_health || po.health < po.max_health ||
            pg.layer != f1_racer::kTrackLayerGround || po.layer != f1_racer::kTrackLayerOverpass) {
            std::fprintf(stderr, "Cross-layer collision leaked! sfx=%u hg=%.1f ho=%.1f\n",
                         collision_sfx_count, pg.health, po.health);
            return 186;
        }

        // Cross-layer slipstream isolation check: car_o directly behind car_g on different layer.
        const wope::Vec2 trail_pos = cross_pos - qg.tangent * 24.0F;
        reg.get<wope::components::TransformComponent>(car_g).position = {cross_pos.x, cross_pos.y, 0.0F};
        reg.get<wope::components::TransformComponent>(car_o).position = {trail_pos.x, trail_pos.y, 0.0F};
        auto& pg_mut = reg.get<f1_racer::CarPhysicsComponent>(car_g);
        auto& po_mut = reg.get<f1_racer::CarPhysicsComponent>(car_o);
        pg_mut.heading = std::atan2(qg.tangent.y, qg.tangent.x);
        pg_mut.velocity = qg.tangent * 110.0F;
        pg_mut.forward_speed = 110.0F;
        pg_mut.layer = f1_racer::kTrackLayerGround;
        po_mut.heading = std::atan2(qg.tangent.y, qg.tangent.x);
        po_mut.velocity = qg.tangent * 110.0F;
        po_mut.forward_speed = 110.0F;
        po_mut.layer = f1_racer::kTrackLayerOverpass;
        world.run_phase(wope::ecs::SystemPhase::Update, 1.0F / 60.0F);
        if (po_mut.slipstream_factor > 0.001F) {
            std::fprintf(stderr, "Cross-layer slipstream leaked: %.3f\n", po_mut.slipstream_factor);
            return 187;
        }
    }

    // 3) Verify seamless forward (0 -> 1 -> 0) and reverse (1 -> 0) bridge ramp transitions.
    wope::usize entry_idx = 0U;
    bool found_entry = false;
    for (wope::usize i = 0U; i < sn; ++i) {
        const wope::usize prev = (i + sn - 1U) % sn;
        if (suzuka.samples[prev].layer == f1_racer::kTrackLayerGround &&
            suzuka.samples[i].layer == f1_racer::kTrackLayerOverpass) {
            entry_idx = i;
            found_entry = true;
            break;
        }
    }
    if (!found_entry) {
        return 188;
    }

    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto& reg = world.registry();
        world.add_system<f1_racer::AIRacerSystem>(wope::ecs::SystemPhase::Update, &suzuka);
        world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &suzuka,
                                                     events);

        const auto& start_smp = suzuka.samples[(entry_idx + sn - 6U) % sn];
        const auto car = world.create_entity();
        reg.emplace<wope::components::TransformComponent>(
            car, wope::components::TransformComponent{.position = {start_smp.pos.x, start_smp.pos.y, 0.0F}});
        reg.emplace<f1_racer::CarIdentityComponent>(
            car, f1_racer::CarIdentityComponent{.car_index = 0U, .is_player = false});
        reg.emplace<f1_racer::CarInputComponent>(car);
        reg.emplace<f1_racer::CarPhysicsComponent>(
            car, f1_racer::CarPhysicsComponent{
                     .heading = std::atan2(start_smp.tangent.y, start_smp.tangent.x),
                     .velocity = start_smp.tangent * 90.0F,
                     .forward_speed = 90.0F,
                     .layer = f1_racer::kTrackLayerGround,
                 });
        reg.emplace<f1_racer::AIControllerComponent>(
            car, f1_racer::AIControllerComponent{.pace = 1.0F, .autopilot_enabled = true});

        bool reached_overpass = false;
        bool returned_ground = false;
        for (int step = 0; step < 360; ++step) {
            world.run_phase(wope::ecs::SystemPhase::Update, 1.0F / 60.0F);
            const auto& ph = reg.get<f1_racer::CarPhysicsComponent>(car);
            const auto& tf = reg.get<wope::components::TransformComponent>(car);
            const auto q = suzuka.sample_at({tf.position.x, tf.position.y}, ph.layer);
            if (std::abs(q.signed_offset) > suzuka.corridor_half_width + 1.5F) {
                std::fprintf(stderr, "Ramp transition escaped corridor at step %d\n", step);
                return 189;
            }
            if (ph.layer == f1_racer::kTrackLayerOverpass) {
                reached_overpass = true;
            } else if (reached_overpass && ph.layer == f1_racer::kTrackLayerGround) {
                returned_ground = true;
                break;
            }
        }
        if (!reached_overpass || !returned_ground) {
            std::fprintf(stderr, "Forward ramp transition failed: ov=%d ret=%d\n",
                         reached_overpass ? 1 : 0, returned_ground ? 1 : 0);
            return 190;
        }
    }

    // Reverse ramp transition (1 -> 0): start 3 samples into overpass, drive backwards across seam.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto& reg = world.registry();
        world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &suzuka,
                                                     events);

        const auto& rev_smp = suzuka.samples[(entry_idx + 3U) % sn];
        const wope::Vec2 back_dir = -rev_smp.tangent;
        const auto car = world.create_entity();
        reg.emplace<wope::components::TransformComponent>(
            car, wope::components::TransformComponent{.position = {rev_smp.pos.x, rev_smp.pos.y, 0.0F}});
        reg.emplace<f1_racer::CarIdentityComponent>(car, f1_racer::CarIdentityComponent{.car_index = 0U});
        reg.emplace<f1_racer::CarInputComponent>(car, f1_racer::CarInputComponent{.throttle = 1.0F});
        reg.emplace<f1_racer::CarPhysicsComponent>(
            car, f1_racer::CarPhysicsComponent{
                     .heading = std::atan2(back_dir.y, back_dir.x),
                     .velocity = back_dir * 85.0F,
                     .forward_speed = 85.0F,
                     .layer = f1_racer::kTrackLayerOverpass,
                 });

        bool descended_back = false;
        for (int step = 0; step < 90; ++step) {
            world.run_phase(wope::ecs::SystemPhase::Update, 1.0F / 60.0F);
            const auto& ph = reg.get<f1_racer::CarPhysicsComponent>(car);
            if (ph.layer == f1_racer::kTrackLayerGround) {
                descended_back = true;
                break;
            }
        }
        if (!descended_back) {
            std::fprintf(stderr, "Reverse ramp transition 1 -> 0 failed\n");
            return 191;
        }
    }

    // 3b) Ramp-seam continuity: two cars straddling a ramp boundary (layer 0 vs layer 1, adjacent
    //     in spline_s) must STILL collide and slipstream rather than ghosting through each other.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto& reg = world.registry();
        world.add_system<f1_racer::CarPhysicsSystem>(wope::ecs::SystemPhase::Update, &suzuka,
                                                     events);

        const auto& pre_seam = suzuka.samples[(entry_idx + sn - 1U) % sn];
        const auto& post_seam = suzuka.samples[entry_idx];
        const wope::Vec2 mid_seam = wope::lerp(pre_seam.pos, post_seam.pos, 0.5F);
        const wope::Vec2 dir = post_seam.tangent;

        const auto rear_car = world.create_entity();
        reg.emplace<wope::components::TransformComponent>(
            rear_car, wope::components::TransformComponent{
                          .position = {mid_seam.x - dir.x * 4.0F, mid_seam.y - dir.y * 4.0F, 0.0F}});
        reg.emplace<f1_racer::CarIdentityComponent>(rear_car,
                                                    f1_racer::CarIdentityComponent{.car_index = 0U});
        reg.emplace<f1_racer::CarInputComponent>(rear_car,
                                                 f1_racer::CarInputComponent{.throttle = 1.0F});
        reg.emplace<f1_racer::CarPhysicsComponent>(
            rear_car, f1_racer::CarPhysicsComponent{
                          .heading = std::atan2(dir.y, dir.x),
                          .velocity = dir * 130.0F,
                          .forward_speed = 130.0F,
                          .layer = f1_racer::kTrackLayerGround,
                      });

        const auto lead_car = world.create_entity();
        reg.emplace<wope::components::TransformComponent>(
            lead_car, wope::components::TransformComponent{
                          .position = {mid_seam.x + dir.x * 4.0F, mid_seam.y + dir.y * 4.0F, 0.0F}});
        reg.emplace<f1_racer::CarIdentityComponent>(lead_car,
                                                    f1_racer::CarIdentityComponent{.car_index = 1U});
        reg.emplace<f1_racer::CarInputComponent>(lead_car);
        reg.emplace<f1_racer::CarPhysicsComponent>(
            lead_car, f1_racer::CarPhysicsComponent{
                          .heading = std::atan2(dir.y, dir.x),
                          .velocity = dir * 70.0F,
                          .forward_speed = 70.0F,
                          .layer = f1_racer::kTrackLayerOverpass,
                      });

        world.run_phase(wope::ecs::SystemPhase::Update, 1.0F / 60.0F);
        const auto& rear_tf = reg.get<wope::components::TransformComponent>(rear_car);
        const auto& lead_tf = reg.get<wope::components::TransformComponent>(lead_car);
        const auto& rear_ph = reg.get<f1_racer::CarPhysicsComponent>(rear_car);
        const auto& lead_ph = reg.get<f1_racer::CarPhysicsComponent>(lead_car);
        const wope::f32 sep = wope::distance(wope::Vec2{rear_tf.position.x, rear_tf.position.y},
                                             wope::Vec2{lead_tf.position.x, lead_tf.position.y});
        if (sep < 11.5F || lead_ph.forward_speed <= 75.0F || rear_ph.forward_speed >= 125.0F) {
            std::fprintf(stderr, "Ramp-seam collision ghosted: sep=%.2f lead=%.1f rear=%.1f\n", sep,
                         lead_ph.forward_speed, rear_ph.forward_speed);
            return 197;
        }

        // Slipstream continuity across the ramp seam: rear car 32 units behind lead car.
        const auto& draft_rear_smp = suzuka.samples[(entry_idx + sn - 3U) % sn];
        const auto& draft_lead_smp = suzuka.samples[(entry_idx + 1U) % sn];
        const wope::Vec2 draft_dir =
            wope::normalized(draft_lead_smp.pos - draft_rear_smp.pos);
        reg.get<wope::components::TransformComponent>(rear_car).position = {
            draft_rear_smp.pos.x, draft_rear_smp.pos.y, 0.0F};
        reg.get<wope::components::TransformComponent>(lead_car).position = {
            draft_lead_smp.pos.x, draft_lead_smp.pos.y, 0.0F};
        auto& rp = reg.get<f1_racer::CarPhysicsComponent>(rear_car);
        auto& lp = reg.get<f1_racer::CarPhysicsComponent>(lead_car);
        rp.heading = std::atan2(draft_dir.y, draft_dir.x);
        rp.velocity = draft_dir * 120.0F;
        rp.forward_speed = 120.0F;
        rp.layer = f1_racer::kTrackLayerGround;
        rp.slipstream_factor = 0.0F;
        lp.heading = std::atan2(draft_dir.y, draft_dir.x);
        lp.velocity = draft_dir * 120.0F;
        lp.forward_speed = 120.0F;
        lp.layer = f1_racer::kTrackLayerOverpass;
        world.run_phase(wope::ecs::SystemPhase::Update, 1.0F / 60.0F);
        if (rp.slipstream_factor <= 0.05F) {
            std::fprintf(stderr, "Ramp-seam slipstream dropped: %.3f\n", rp.slipstream_factor);
            return 198;
        }
    }

    // 4) Visual depth sorting (sort_layer 0 vs 20) & layer-routed skid/FX buffers.
    {
        wope::ecs::World world{};
        auto& reg = world.registry();
        const auto state_e = world.create_entity();
        auto& state = reg.emplace<f1_racer::RaceStateComponent>(state_e);
        state.phase = f1_racer::RacePhase::Racing;
        state.weather = f1_racer::WeatherType::Sunshine;

        auto make_vis_car = [&](wope::u32 idx, wope::u8 layer, wope::Vec2 pos, wope::Vec2 tan) {
            const auto e = world.create_entity();
            reg.emplace<wope::components::TransformComponent>(
                e, wope::components::TransformComponent{.position = {pos.x, pos.y, 0.0F}});
            reg.emplace<wope::components::SpriteComponent>(e);
            reg.emplace<f1_racer::CarIdentityComponent>(
                e, f1_racer::CarIdentityComponent{.car_index = idx, .livery_index = idx});
            reg.emplace<f1_racer::CarInputComponent>(e, f1_racer::CarInputComponent{.brake = 1.0F});
            reg.emplace<f1_racer::CarPhysicsComponent>(
                e, f1_racer::CarPhysicsComponent{
                       .heading = std::atan2(tan.y, tan.x),
                       .velocity = tan * 120.0F,
                       .forward_speed = 120.0F,
                       .lateral_speed = 45.0F,
                       .ers_active = true,
                       .surface = f1_racer::SurfaceType::Asphalt,
                       .drifting = true,
                       .layer = layer,
                   });
            return e;
        };

        const auto cg = make_vis_car(0U, f1_racer::kTrackLayerGround, suzuka.samples[cross_g].pos,
                                     suzuka.samples[cross_g].tangent);
        const auto co = make_vis_car(1U, f1_racer::kTrackLayerOverpass, suzuka.samples[cross_o].pos,
                                     suzuka.samples[cross_o].tangent);

        f1_racer::CarVisualSyncSystem vis{state_e, entt::null};
        vis.set_track(&suzuka);
        for (int step = 0; step < 6; ++step) {
            vis.update(reg, 1.0F / 60.0F);
        }
        if (reg.get<wope::components::SpriteComponent>(cg).sort_layer != 0 ||
            reg.get<wope::components::SpriteComponent>(co).sort_layer != 20) {
            return 192;
        }
        const auto& sk_ground = state.skids.layer(f1_racer::kTrackLayerGround);
        const auto& sk_over = state.skids.layer(f1_racer::kTrackLayerOverpass);
        const auto& fx_ground = state.fx_particles.layer(f1_racer::kTrackLayerGround);
        const auto& fx_over = state.fx_particles.layer(f1_racer::kTrackLayerOverpass);
        if (sk_ground.empty() || sk_over.empty() || fx_ground.empty() || fx_over.empty()) {
            std::fprintf(stderr, "Layer particle routing failed: sk=%zu osk=%zu fx=%zu ofx=%zu\n",
                         sk_ground.size(), sk_over.size(), fx_ground.size(), fx_over.size());
            return 193;
        }
    }

    // 4b) Rain overpass drop shadow must darken all underpass shadow pixels (no bright puddles).
    {
        const auto rain_rgba =
            f1_racer::build_track_texture_rgba(suzuka, f1_racer::WeatherType::Rain);
        const wope::Vec2 shadow_world = cross_pos + wope::Vec2{6.0F, 7.0F};
        const wope::u32 sx = static_cast<wope::u32>(shadow_world.x * f1_racer::kWorldArtScaleF);
        const wope::u32 sy = static_cast<wope::u32>(shadow_world.y * f1_racer::kWorldArtScaleF);
        for (wope::u32 dy = 0U; dy < 8U; ++dy) {
            for (wope::u32 dx = 0U; dx < 8U; ++dx) {
                const wope::usize off =
                    (static_cast<wope::usize>(sy + dy) * f1_racer::kTrackTexWidth + (sx + dx)) *
                    4U;
                if (rain_rgba[off] > 45U || rain_rgba[off + 1U] > 50U ||
                    rain_rgba[off + 2U] > 65U) {
                    std::fprintf(stderr, "Unshadowed rain pixel under overpass: (%u,%u,%u)\n",
                                 rain_rgba[off], rain_rgba[off + 1U], rain_rgba[off + 2U]);
                    return 199;
                }
            }
        }
    }

    // 5) Snapshot roundtrip of CarPhysicsComponent::layer, invalid-layer rejection,
    //    and 2-peer rollback zero-desync on Suzuka.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto& reg = world.registry();
        const auto state_e = world.create_entity();
        auto& state = reg.emplace<f1_racer::RaceStateComponent>(state_e);
        state.circuit_id = f1_racer::CircuitId::Suzuka;
        state.phase = f1_racer::RacePhase::Racing;
        std::array<entt::entity, f1_racer::kCarCount> cars{};
        spawn_cars(world, suzuka, true, cars);

        f1_racer::F1Simulation sim{reg, events};
        sim.reset(f1_racer::F1SimConfig{.circuit_id = f1_racer::CircuitId::Suzuka}, &suzuka,
                  state_e, cars);

        std::vector<wope::u8> snap_ground{};
        {
            wope::net::ByteWriter w0{snap_ground};
            sim.save_state(w0);
        }

        reg.get<f1_racer::CarPhysicsComponent>(cars[0]).layer = f1_racer::kTrackLayerOverpass;
        std::vector<wope::u8> snap{};
        wope::net::ByteWriter writer{snap};
        sim.save_state(writer);

        reg.get<f1_racer::CarPhysicsComponent>(cars[0]).layer = f1_racer::kTrackLayerGround;
        wope::net::ByteReader reader{snap};
        if (!sim.load_state(reader) ||
            reg.get<f1_racer::CarPhysicsComponent>(cars[0]).layer !=
                f1_racer::kTrackLayerOverpass) {
            return 194;
        }

        // Locate the exact layer byte and verify load_state rejects out-of-range layer values.
        wope::usize layer_offset = snap.size();
        for (wope::usize b = 0U; b < snap.size() && b < snap_ground.size(); ++b) {
            if (snap[b] != snap_ground[b]) {
                layer_offset = b;
                break;
            }
        }
        if (layer_offset >= snap.size()) {
            return 194;
        }
        snap[layer_offset] = f1_racer::kTrackLayerCount;
        wope::net::ByteReader bad_reader{snap};
        if (sim.load_state(bad_reader)) {
            std::fprintf(stderr, "load_state accepted invalid layer byte %u\n",
                         static_cast<unsigned>(f1_racer::kTrackLayerCount));
            return 194;
        }
    }

    {
        constexpr wope::u32 kPeerCount = 2U;
        constexpr wope::u32 kTargetTicks = 420U;
        const std::array<wope::net::PeerId, kPeerCount> peer_ids = {101U, 202U};
        wope::net::LoopbackNetwork net{wope::net::SimulatedLinkConfig{
            .base_latency_ms = 45U,
            .jitter_ms = 15U,
            .packet_loss_rate = 0.08F,
            .rng_seed = 0xB81D6E01ULL,
        }};
        const wope::net::SessionConfig sess_cfg{
            .max_players = f1_racer::kCarCount,
            .input_delay = 2U,
            .max_rollback_frames = 12U,
            .checksum_interval = 30U,
            .heartbeat_interval_s = 0.5F,
            .disconnect_timeout_s = 8.0F,
        };
        std::array<std::unique_ptr<wope::net::LoopbackTransport>, kPeerCount> transports{};
        std::array<std::unique_ptr<wope::net::SessionManager>, kPeerCount> sessions{};
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            transports[p] = std::make_unique<wope::net::LoopbackTransport>(net, peer_ids[p]);
            sessions[p] = std::make_unique<wope::net::SessionManager>(*transports[p], sess_cfg);
        }
        if (!sessions[0]->create_room("BRDG") || !sessions[1]->join_room(peer_ids[0], "BRDG")) {
            return 195;
        }
        for (wope::u32 step = 0U; step < 240U; ++step) {
            net.advance_time_ms(16U);
            sessions[0]->update(0.016F);
            sessions[1]->update(0.016F);
            if (sessions[0]->occupied_count() == kPeerCount &&
                sessions[1]->state() == wope::net::SessionState::Lobby) {
                break;
            }
        }
        sessions[0]->set_local_ready(true);
        sessions[1]->set_local_ready(true);
        for (wope::u32 step = 0U; step < 240U && !sessions[0]->all_ready(); ++step) {
            net.advance_time_ms(16U);
            sessions[0]->update(0.016F);
            sessions[1]->update(0.016F);
        }
        const wope::u64 match_seed =
            f1_racer::encode_match_seed(f1_racer::CircuitId::Suzuka, 0xB81D6E00ULL);
        if (!sessions[0]->start_match(match_seed)) {
            return 195;
        }
        for (wope::u32 step = 0U; step < 240U; ++step) {
            net.advance_time_ms(16U);
            sessions[0]->update(0.016F);
            sessions[1]->update(0.016F);
            if (sessions[0]->state() == wope::net::SessionState::InGame &&
                sessions[1]->state() == wope::net::SessionState::InGame) {
                break;
            }
        }

        struct BridgePeerRig {
            f1_racer::TrackData track{};
            wope::ecs::World world{};
            wope::EventBus events{};
            entt::entity state_e{entt::null};
            std::array<entt::entity, f1_racer::kCarCount> cars{};
            std::unique_ptr<f1_racer::F1Simulation> sim{};
            std::unique_ptr<wope::net::RollbackSession> rb{};
        };
        std::array<std::unique_ptr<BridgePeerRig>, kPeerCount> rigs{};
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            const auto rb_cfg = sessions[p]->build_rollback_config();
            const wope::u64 peer_seed = sessions[p]->match_seed();
            auto rig = std::make_unique<BridgePeerRig>();
            rig->track = f1_racer::build_track(f1_racer::CircuitId::Suzuka);
            rig->state_e = rig->world.create_entity();
            auto& st = rig->world.registry().emplace<f1_racer::RaceStateComponent>(rig->state_e);
            st.circuit_id = f1_racer::CircuitId::Suzuka;
            st.phase = f1_racer::RacePhase::GridCountdown;
            st.is_multiplayer = true;
            st.human_count = rb_cfg.player_count;
            st.local_car_index = rb_cfg.local_player_index;
            st.rng = wope::DeterministicRng{peer_seed ^ 0xA5A55A5AF1C4ULL};
            spawn_mp_cars(rig->world, rig->track, st, rb_cfg.player_count,
                          rb_cfg.local_player_index, rig->cars);
            rig->sim = std::make_unique<f1_racer::F1Simulation>(rig->world.registry(), rig->events);
            rig->sim->reset(
                f1_racer::F1SimConfig{
                    .circuit_id = f1_racer::CircuitId::Suzuka,
                    .match_seed = peer_seed,
                    .is_multiplayer = true,
                    .human_count = rb_cfg.player_count,
                    .local_player_slot = rb_cfg.local_player_index,
                    .total_laps = f1_racer::kTotalLaps,
                },
                &rig->track, rig->state_e, rig->cars);
            rig->rb = std::make_unique<wope::net::RollbackSession>(*rig->sim, *transports[p],
                                                                   rb_cfg);
            rigs[p] = std::move(rig);
        }

        for (wope::u32 iter = 0U; iter < 1600U; ++iter) {
            net.advance_time_ms(16U);
            bool done = true;
            for (wope::u32 p = 0U; p < kPeerCount; ++p) {
                if (iter < 30U) {
                    sessions[p]->update(0.016F);
                }
                const wope::u32 cur = rigs[p]->rb->stats().current_tick;
                if (cur < kTargetTicks) {
                    done = false;
                    (void)rigs[p]->rb->advance_frame(make_test_driver_input(p, cur));
                } else {
                    rigs[p]->rb->poll_network();
                }
            }
            if (done) {
                break;
            }
        }
        for (wope::u32 flush = 0U; flush < 30U; ++flush) {
            net.advance_time_ms(16U);
            rigs[0]->rb->poll_network();
            rigs[1]->rb->poll_network();
        }
        if (rigs[0]->rb->stats().desync_count != 0U || rigs[1]->rb->stats().desync_count != 0U ||
            wope::net::compute_simulation_hash(*rigs[0]->sim) !=
                wope::net::compute_simulation_hash(*rigs[1]->sim)) {
            return 196;
        }
    }

    return 0;
}

int test_speed_based_camera_zoom() {
    // Starts slightly zoomed in at standstill and monotonically zooms out toward kMinCameraZoom.
    const wope::f32 z0 = f1_racer::compute_speed_camera_zoom(0.0F);
    const wope::f32 z_deadzone = f1_racer::compute_speed_camera_zoom(f1_racer::kSpeedZoomMinSpeed);
    const wope::f32 z_low = f1_racer::compute_speed_camera_zoom(60.0F);
    const wope::f32 z_mid = f1_racer::compute_speed_camera_zoom(125.0F);
    const wope::f32 z_fast = f1_racer::compute_speed_camera_zoom(185.0F);
    const wope::f32 z_ers = f1_racer::compute_speed_camera_zoom(f1_racer::kSpeedZoomMaxSpeed);
    const wope::f32 z_over = f1_racer::compute_speed_camera_zoom(400.0F);

    if (std::abs(z0 - f1_racer::kSpeedZoomStartZoom) > 1.0e-5F || z0 <= 1.0F) {
        return 200;
    }
    if (std::abs(z_deadzone - z0) > 1.0e-5F) {
        return 201;
    }
    if (!(z0 > z_low && z_low > z_mid && z_mid > z_fast && z_fast > z_ers)) {
        return 202;
    }
    if (std::abs(z_ers - f1_racer::kMinCameraZoom) > 1.0e-5F ||
        std::abs(z_over - f1_racer::kMinCameraZoom) > 1.0e-5F) {
        return 203;
    }
    // Symmetric for reverse speed & safe for non-finite inputs.
    if (std::abs(f1_racer::compute_speed_camera_zoom(-125.0F) - z_mid) > 1.0e-5F) {
        return 204;
    }
    if (std::abs(f1_racer::compute_speed_camera_zoom(std::numeric_limits<wope::f32>::quiet_NaN()) -
                 f1_racer::kSpeedZoomStartZoom) > 1.0e-5F) {
        return 205;
    }

    // Asymmetric smoothing: zooming out responds faster than zooming back in.
    const wope::f32 step_out =
        f1_racer::step_speed_camera_zoom(f1_racer::kSpeedZoomStartZoom, 215.0F, 0.10F);
    const wope::f32 step_in =
        f1_racer::step_speed_camera_zoom(f1_racer::kSpeedZoomMinZoom, 0.0F, 0.10F);
    const wope::f32 delta_out = f1_racer::kSpeedZoomStartZoom - step_out;
    const wope::f32 delta_in = step_in - f1_racer::kSpeedZoomMinZoom;
    if (!(delta_out > delta_in && delta_in > 0.0F)) {
        return 206;
    }
    if (std::abs(f1_racer::step_speed_camera_zoom(f1_racer::kSpeedZoomStartZoom, 215.0F, 0.0F) -
                 f1_racer::kMinCameraZoom) > 1.0e-5F) {
        return 207;
    }

    // End-to-end 2D CarVisualSyncSystem drives CameraComponent::zoom from player speed.
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto track = f1_racer::build_track(f1_racer::CircuitId::Monza);
    const auto state_e = world.create_entity();
    auto& st = reg.emplace<f1_racer::RaceStateComponent>(state_e);
    st.phase = f1_racer::RacePhase::Racing;
    st.destructibles_broken.assign(track.destructibles.size(), 0U);

    const auto cam_e = world.create_entity();
    reg.emplace<wope::components::TransformComponent>(cam_e);
    auto& cam = reg.emplace<wope::components::CameraComponent>(
        cam_e, wope::components::CameraComponent{
                   .zoom = f1_racer::kDefaultCameraZoom,
                   .min_zoom = f1_racer::kMinCameraZoom,
                   .max_zoom = f1_racer::kMaxCameraZoom,
                   .is_primary = true,
               });
    auto& follow = reg.emplace<wope::components::CameraFollow2DComponent>(cam_e);
    follow.snap_next_frame = true;

    std::array<entt::entity, f1_racer::kCarCount> cars{};
    spawn_cars(world, track, false, cars);
    const entt::entity player_e = cars[f1_racer::kPlayerStartSlot];
    for (auto car_e : cars) {
        reg.emplace<wope::components::SpriteComponent>(car_e);
    }

    f1_racer::CarVisualSyncSystem vis{state_e, cam_e};
    vis.set_track(&track);

    // Frame 1 stationary snap: zoomed in at kSpeedZoomStartZoom.
    vis.update(reg, 1.0F / 60.0F);
    follow.snap_next_frame = false;
    if (std::abs(cam.zoom - f1_racer::kSpeedZoomStartZoom) > 1.0e-4F) {
        return 208;
    }

    // High-speed cruise zooms out smoothly below 1.0x toward kMinCameraZoom.
    auto& p_phys = reg.get<f1_racer::CarPhysicsComponent>(player_e);
    p_phys.velocity = {205.0F, 0.0F};
    p_phys.forward_speed = 205.0F;
    wope::f32 prev_zoom = cam.zoom;
    for (int i = 0; i < 60; ++i) {
        vis.update(reg, 1.0F / 60.0F);
        if (cam.zoom > prev_zoom + 1.0e-5F || cam.zoom < f1_racer::kMinCameraZoom - 1.0e-5F) {
            return 209;
        }
        prev_zoom = cam.zoom;
    }
    if (cam.zoom >= 0.85F) {
        return 210;
    }

    // Braking to a stop smoothly zooms back in.
    const wope::f32 high_speed_zoom = cam.zoom;
    p_phys.velocity = {0.0F, 0.0F};
    p_phys.forward_speed = 0.0F;
    for (int i = 0; i < 90; ++i) {
        vis.update(reg, 1.0F / 60.0F);
    }
    if (!(cam.zoom > high_speed_zoom + 0.25F && cam.zoom <= f1_racer::kSpeedZoomStartZoom + 1.0e-4F)) {
        return 211;
    }

    // Snap flag immediately resets to exact target speed zoom.
    follow.snap_next_frame = true;
    vis.update(reg, 1.0F / 60.0F);
    if (std::abs(cam.zoom - f1_racer::kSpeedZoomStartZoom) > 1.0e-4F) {
        return 212;
    }
    return 0;
}

}  // namespace

int main() {
    if (const int rc = test_time_formatting(); rc != 0) {
        return rc;
    }
    if (const int rc = test_tracks_and_art(); rc != 0) {
        return rc;
    }
    if (const int rc = test_cups_and_islands_bridges(); rc != 0) {
        return rc;
    }
    if (const int rc = test_overpass_bridge_layers(); rc != 0) {
        return rc;
    }
    if (const int rc = test_physics_and_barriers(); rc != 0) {
        return rc;
    }
    if (const int rc = test_ice_physics(); rc != 0) {
        return rc;
    }
    if (const int rc = test_anti_cheat_sectors(); rc != 0) {
        return rc;
    }
    if (const int rc = test_full_ai_races(); rc != 0) {
        return rc;
    }
    if (const int rc = test_finish_remaining_ai_helper(); rc != 0) {
        return rc;
    }
    if (const int rc = test_input_frame_roundtrip(); rc != 0) {
        return rc;
    }
    if (const int rc = test_simulation_snapshot_determinism(); rc != 0) {
        return rc;
    }
    if (const int rc = test_multiplayer_rollback_zero_desync(); rc != 0) {
        return rc;
    }
    if (const int rc = test_web_transport_native(); rc != 0) {
        return rc;
    }
    if (const int rc = test_multiplayer_disconnect_ai_takeover(); rc != 0) {
        return rc;
    }
    if (const int rc = test_damage_smoke_and_explosion(); rc != 0) {
        return rc;
    }
    if (const int rc = test_world_effects(); rc != 0) {
        return rc;
    }
    if (const int rc = test_weather_system(); rc != 0) {
        return rc;
    }
    if (const int rc = test_speed_based_camera_zoom(); rc != 0) {
        return rc;
    }
    return 0;
}
