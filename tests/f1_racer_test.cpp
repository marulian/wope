#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

#include "f1_art.hpp"
#include "f1_components.hpp"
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
            car, f1_racer::CarPhysicsComponent{.heading = slot.heading});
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
    const std::array<f1_racer::CircuitId, 3> circuits = {
        f1_racer::CircuitId::Monza,
        f1_racer::CircuitId::Monaco,
        f1_racer::CircuitId::Suzuka,
    };

    for (auto cid : circuits) {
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

        // Non-self-intersection check between non-adjacent samples.
        const wope::usize n = track.samples.size();
        const wope::f32 min_sep = 2.0F * track.road_half_width;
        for (wope::usize i = 0U; i < n; ++i) {
            for (wope::usize j = i + 32U; j < n; ++j) {
                const wope::usize wrap_dist = std::min(j - i, n - (j - i));
                if (wrap_dist < 32U) {
                    continue;
                }
                const wope::f32 d = wope::distance(track.samples[i].pos, track.samples[j].pos);
                if (d < min_sep) {
                    std::fprintf(stderr,
                                 "Track %s self-overlap (%zu,%zu): dist=%.2f < %.2f\n",
                                 track.short_name, i, j, d, min_sep);
                    return 22;
                }
            }
        }

        // All 6 starting grid slots must sit on asphalt.
        for (wope::u32 slot = 0U; slot < f1_racer::kCarCount; ++slot) {
            const auto q = track.sample_at(track.grid_slots[slot].pos);
            if (q.surface != f1_racer::SurfaceType::Asphalt) {
                std::fprintf(stderr, "Track %s grid slot %u surface=%u (not asphalt)\n",
                             track.short_name, slot, static_cast<unsigned>(q.surface));
                return 23;
            }
        }

        // Art buffer checks.
        const auto track_rgba = f1_racer::build_track_texture_rgba(track);
        const wope::usize expected_track_bytes =
            static_cast<wope::usize>(f1_racer::kTrackWidth) *
            static_cast<wope::usize>(f1_racer::kTrackHeight) * 4U;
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
    const std::array<f1_racer::CircuitId, 3> circuits = {
        f1_racer::CircuitId::Monza,
        f1_racer::CircuitId::Monaco,
        f1_racer::CircuitId::Suzuka,
    };

    constexpr wope::f32 kDt = 1.0F / 60.0F;
    constexpr wope::u32 kMaxTicks = 12000U;  // 200 simulated seconds max.

    for (auto cid : circuits) {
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

}  // namespace

int main() {
    if (const int rc = test_time_formatting(); rc != 0) {
        return rc;
    }
    if (const int rc = test_tracks_and_art(); rc != 0) {
        return rc;
    }
    if (const int rc = test_physics_and_barriers(); rc != 0) {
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
    return 0;
}
