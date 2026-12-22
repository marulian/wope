#include "f1_simulation.hpp"

#include <algorithm>
#include <cstdio>
#include <entt/entity/registry.hpp>

#include "f1_systems.hpp"
#include "wope/core/events.hpp"
#include "wope/core/log.hpp"
#include "wope/ecs/components/transform.hpp"

namespace f1_racer {

F1Simulation::F1Simulation(entt::registry& registry, wope::EventBus& events)
    : registry_(registry),
      events_(events),
      phys_sys_(nullptr, events_),
      timing_sys_(nullptr, events_, entt::null) {}

void F1Simulation::set_track(const TrackData* track) noexcept {
    track_ = track;
    ai_sys_.set_track(track_);
    phys_sys_.set_track(track_);
    timing_sys_.set_track(track_);
}

void F1Simulation::reset(const F1SimConfig& cfg, const TrackData* track, entt::entity state_entity,
                         const std::array<entt::entity, kCarCount>& car_entities) {
    config_ = cfg;
    state_entity_ = state_entity;
    car_entities_ = car_entities;
    timing_sys_.set_state_entity(state_entity_);
    set_track(track);
    highest_tick_ = 0U;
    logged_laps_.fill(0U);
    logged_final_ = false;
    wreck_banner_shown_ = false;
    go_flash_timer_ = 0.0F;
}

void F1Simulation::decay_visual_timers(wope::f32 dt) noexcept {
    if (go_flash_timer_ > 0.0F) {
        go_flash_timer_ = std::max(0.0F, go_flash_timer_ - dt);
    }
}

void F1Simulation::flush_pending_logs(const RaceStateComponent& state) {
    const auto& roster = get_driver_roster();
    for (wope::u32 i = 0U; i < kCarCount; ++i) {
        const entt::entity e = car_entities_[i];
        if (e == entt::null || !registry_.valid(e) ||
            !registry_.all_of<RacerTimingComponent>(e)) {
            continue;
        }
        const auto& t = registry_.get<RacerTimingComponent>(e);
        const wope::u32 done = static_cast<wope::u32>(t.lap_times.size());
        while (logged_laps_[i] < done) {
            const wope::u32 lap_idx = logged_laps_[i];
            const wope::f32 lt = t.lap_times[lap_idx];
            wope::f32 cum = 0.0F;
            for (wope::u32 k = 0U; k <= lap_idx; ++k) {
                cum += t.lap_times[k];
            }
            char msg[160]{};
            std::snprintf(msg, sizeof(msg), "%s LAP %u/%u: %s (TOTAL %s)", roster[i].code,
                          lap_idx + 1U, state.total_laps, format_lap_time(lt).c_str(),
                          format_lap_time(cum).c_str());
            wope::Log::write(wope::LogLevel::Info, "F1Timing", msg);
            ++logged_laps_[i];
        }
    }

    if (state.phase == RacePhase::Results && !logged_final_ && track_ != nullptr) {
        logged_final_ = true;
        log_final_leaderboard(registry_, state, *track_);
    }
}

void F1Simulation::advance_tick(wope::u32 tick, std::span<const wope::PlayerInputFrame> inputs) {
    advance_tick_with_context(wope::net::TickContext{.tick = tick}, inputs);
}

void F1Simulation::advance_tick_with_context(const wope::net::TickContext& ctx,
                                             std::span<const wope::PlayerInputFrame> inputs) {
    if (track_ == nullptr || state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return;
    }

    const wope::u32 tick = ctx.tick;
    auto& state = registry_.get<RaceStateComponent>(state_entity_);
    const bool is_resim = ctx.is_resimulating || (tick < highest_tick_);
    state.suppress_side_effects = is_resim;
    if (!is_resim) {
        highest_tick_ = tick + 1U;
    }

    if (state.phase == RacePhase::Results || state.phase == RacePhase::CircuitSelect ||
        state.phase == RacePhase::MultiplayerLobby || state.phase == RacePhase::Paused) {
        if (state.phase == RacePhase::Results && state.is_multiplayer && !is_resim) {
            flush_pending_logs(state);
        }
        state.suppress_side_effects = false;
        return;
    }

    // Countdown phase driven deterministically by simulation tick.
    if (state.phase == RacePhase::GridCountdown) {
        const wope::u32 prev_lights = state.lights_lit;
        state.countdown_timer = static_cast<wope::f32>(tick + 1U) * kFixedDt;
        const wope::u32 target_lights =
            std::min<wope::u32>(5U, static_cast<wope::u32>(state.countdown_timer / 0.55F));
        state.lights_lit = target_lights;
        if (!is_resim && target_lights > prev_lights) {
            events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::CountdownBeep});
        }
        if (tick + 1U >= kCountdownTicks) {
            state.phase = RacePhase::Racing;
            state.lights_lit = 0U;
            if (!is_resim) {
                go_flash_timer_ = 1.0F;
                events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::LightsOut});
            }
        }
        state.suppress_side_effects = false;
        return;
    }

    // Apply human player inputs for slots [0..human_count-1], switching dropped peers to AI.
    const wope::u32 human_limit = std::min<wope::u32>(state.human_count, kCarCount);
    for (wope::u32 i = 0U; i < kCarCount; ++i) {
        const entt::entity e = car_entities_[i];
        if (e == entt::null || !registry_.valid(e) ||
            !registry_.all_of<CarIdentityComponent, CarInputComponent, AIControllerComponent,
                              RacerTimingComponent>(e)) {
            continue;
        }
        const auto& id = registry_.get<CarIdentityComponent>(e);
        auto& ai = registry_.get<AIControllerComponent>(e);
        const auto& timing = registry_.get<RacerTimingComponent>(e);

        if (timing.finished && id.is_human) {
            ai.autopilot_enabled = true;
        }
        if (state.is_multiplayer && i < human_limit &&
            (ctx.disconnected_mask & static_cast<wope::u8>(1U << i)) != 0U) {
            ai.autopilot_enabled = true;
        }

        if (id.is_human && !ai.autopilot_enabled) {
            const wope::u32 input_slot = state.is_multiplayer ? i : 0U;
            if (input_slot < inputs.size() && input_slot < human_limit) {
                registry_.get<CarInputComponent>(e) = decode_f1_input(inputs[input_slot]);
            } else {
                registry_.get<CarInputComponent>(e) = CarInputComponent{};
            }
        }
    }

    ai_sys_.update(registry_, kFixedDt);
    phys_sys_.update(registry_, kFixedDt);
    timing_sys_.update(registry_, kFixedDt);

    if (!is_resim && state.is_multiplayer) {
        flush_pending_logs(state);
    }

    if (state.is_multiplayer) {
        wope::u32 humans_total = 0U;
        wope::u32 humans_done = 0U;
        for (wope::u32 i = 0U; i < kCarCount; ++i) {
            const entt::entity e = car_entities_[i];
            if (e == entt::null || !registry_.valid(e)) {
                continue;
            }
            const auto& id = registry_.get<CarIdentityComponent>(e);
            const auto& t = registry_.get<RacerTimingComponent>(e);
            const auto& ph = registry_.get<CarPhysicsComponent>(e);
            if (id.is_human) {
                ++humans_total;
                if (t.finished || ph.destroyed) {
                    ++humans_done;
                }
            }
            if (i == state.local_car_index && !is_resim) {
                if (ph.destroyed && !wreck_banner_shown_) {
                    wreck_banner_shown_ = true;
                    state.player_banner_text = "ENGINE BLOWN! DNF";
                    state.player_banner_color = {244U, 72U, 58U, 255U};
                    state.player_banner_timer = 2.4F;
                } else if (!ph.destroyed) {
                    wreck_banner_shown_ = false;
                }
            }
        }

        if (!state.mp_finish_active && humans_done > 0U) {
            state.mp_finish_active = true;
            state.mp_finish_timer = kMpFinishTimeoutSec;
        }

        if (state.mp_finish_active) {
            if (humans_done < humans_total) {
                state.mp_finish_timer = std::max(0.0F, state.mp_finish_timer - kFixedDt);
            }
            if (humans_done >= humans_total || state.mp_finish_timer <= 0.0F) {
                const bool prev_sup = state.suppress_side_effects;
                state.suppress_side_effects = true;
                finish_remaining_ai_racers(registry_, *track_, events_);
                state.suppress_side_effects = prev_sup;
                state.phase = RacePhase::Results;
                state.mp_finish_active = false;
                if (!is_resim) {
                    flush_pending_logs(state);
                }
            }
        }
    } else {
        if (state.phase == RacePhase::Racing) {
            for (wope::u32 i = 0U; i < kCarCount; ++i) {
                const entt::entity e = car_entities_[i];
                if (e == entt::null || !registry_.valid(e)) {
                    continue;
                }
                const auto& id = registry_.get<CarIdentityComponent>(e);
                const auto& timing = registry_.get<RacerTimingComponent>(e);
                const auto& ph = registry_.get<CarPhysicsComponent>(e);
                if (id.is_player && (timing.finished || ph.destroyed)) {
                    state.phase = RacePhase::CheckeredFlag;
                    state.checkered_timer =
                        ph.destroyed ? 2.8F : static_cast<wope::f32>(kSpCheckeredTicks) * kFixedDt;
                    registry_.get<AIControllerComponent>(e).autopilot_enabled = !ph.destroyed;
                    if (ph.destroyed && !is_resim) {
                        state.player_banner_text = "ENGINE BLOWN! DNF";
                        state.player_banner_color = {244U, 72U, 58U, 255U};
                        state.player_banner_timer = 2.8F;
                    }
                    break;
                }
            }
        } else if (state.phase == RacePhase::CheckeredFlag) {
            state.checkered_timer -= kFixedDt;
            if (state.checkered_timer <= 0.0F) {
                finish_remaining_ai_racers(registry_, *track_, events_);
                state.phase = RacePhase::Results;
                logged_final_ = true;
            }
        }
    }

    state.suppress_side_effects = false;
}

void F1Simulation::save_state(wope::net::ByteWriter& writer) const {
    if (state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return;
    }
    const auto& state = registry_.get<RaceStateComponent>(state_entity_);

    writer.write_u8(static_cast<wope::u8>(state.circuit_id));
    writer.write_u8(static_cast<wope::u8>(state.phase));
    writer.write_u32(state.total_laps);
    writer.write_f32(state.race_clock);
    writer.write_f32(state.countdown_timer);
    writer.write_u32(state.lights_lit);
    writer.write_f32(state.checkered_timer);
    writer.write_f32(state.overall_best_lap);
    writer.write_u32(state.overall_best_car);
    writer.write_u32(state.overall_best_lap_num);
    writer.write_bool(state.is_multiplayer);
    writer.write_u32(state.human_count);
    writer.write_f32(state.mp_finish_timer);
    writer.write_bool(state.mp_finish_active);
    for (wope::u32 s : state.standings) {
        writer.write_u32(s);
    }

    writer.write_u32(static_cast<wope::u32>(state.lap_log.size()));
    for (const auto& entry : state.lap_log) {
        writer.write_u32(entry.car_index);
        writer.write_u32(entry.lap_number);
        writer.write_u32(entry.race_position);
        writer.write_f32(entry.lap_time_sec);
        writer.write_f32(entry.total_time_sec);
        writer.write_bool(entry.is_personal_best);
        writer.write_bool(entry.is_overall_best);
    }
    writer.write_u32(static_cast<wope::u32>(state.fires.size()));
    for (const auto& f : state.fires) {
        writer.write_vec2(f.pos);
        writer.write_f32(f.radius);
        writer.write_f32(f.life);
        writer.write_f32(f.max_life);
    }
    writer.write_u32(static_cast<wope::u32>(state.destructibles_broken.size()));
    for (wope::u8 broken : state.destructibles_broken) {
        writer.write_u8(broken);
    }
    writer.write_rng(state.rng);

    for (wope::u32 i = 0U; i < kCarCount; ++i) {
        const entt::entity e = car_entities_[i];
        const auto& tf = registry_.get<wope::components::TransformComponent>(e);
        const auto& id = registry_.get<CarIdentityComponent>(e);
        const auto& in = registry_.get<CarInputComponent>(e);
        const auto& phys = registry_.get<CarPhysicsComponent>(e);
        const auto& ai = registry_.get<AIControllerComponent>(e);
        const auto& timing = registry_.get<RacerTimingComponent>(e);

        writer.write_vec3(tf.position);
        writer.write_bool(id.is_human);

        writer.write_f32(in.throttle);
        writer.write_f32(in.brake);
        writer.write_f32(in.steer);
        writer.write_bool(in.ers);

        writer.write_f32(phys.heading);
        writer.write_vec2(phys.velocity);
        writer.write_f32(phys.forward_speed);
        writer.write_f32(phys.lateral_speed);
        writer.write_f32(phys.ers_energy);
        writer.write_bool(phys.ers_active);
        writer.write_f32(phys.slipstream_factor);
        writer.write_f32(phys.collision_radius);
        writer.write_u8(static_cast<wope::u8>(phys.surface));
        writer.write_bool(phys.drifting);
        writer.write_bool(phys.wrong_way);
        writer.write_f32(phys.hit_cooldown);
        writer.write_f32(phys.max_health);
        writer.write_f32(phys.health);
        writer.write_bool(phys.destroyed);
        writer.write_f32(phys.explosion_timer);

        writer.write_f32(ai.pace);
        writer.write_f32(ai.aggression);
        writer.write_f32(ai.preferred_lane);
        writer.write_f32(ai.lap_pace_variance);
        writer.write_f32(ai.current_lane_offset);
        writer.write_vec2(ai.lookahead_target);
        writer.write_f32(ai.stuck_timer);
        writer.write_f32(ai.recovery_timer);
        writer.write_f32(ai.recovery_steer);
        writer.write_bool(ai.autopilot_enabled);

        writer.write_u32(timing.laps_completed);
        writer.write_u8(timing.next_sector);
        writer.write_f32(timing.prev_spline_s);
        writer.write_f32(timing.curr_spline_s);
        writer.write_f32(timing.current_lap_time);
        writer.write_f32(timing.total_race_time);
        writer.write_f32(timing.best_lap_time);
        writer.write_f32(timing.finish_time);
        writer.write_f32(timing.race_progress);
        writer.write_u32(timing.position);
        writer.write_bool(timing.finished);
        writer.write_bool(timing.dnf);
        writer.write_u32(static_cast<wope::u32>(timing.lap_times.size()));
        for (wope::f32 lt : timing.lap_times) {
            writer.write_f32(lt);
        }
    }
}

bool F1Simulation::load_state(wope::net::ByteReader& reader) {
    if (state_entity_ == entt::null || !registry_.valid(state_entity_)) {
        return false;
    }
    auto& state = registry_.get<RaceStateComponent>(state_entity_);

    state.circuit_id = static_cast<CircuitId>(reader.read_u8());
    state.phase = static_cast<RacePhase>(reader.read_u8());
    state.total_laps = reader.read_u32();
    state.race_clock = reader.read_f32();
    state.countdown_timer = reader.read_f32();
    state.lights_lit = reader.read_u32();
    state.checkered_timer = reader.read_f32();
    state.overall_best_lap = reader.read_f32();
    state.overall_best_car = reader.read_u32();
    state.overall_best_lap_num = reader.read_u32();
    state.is_multiplayer = reader.read_bool();
    state.human_count = reader.read_u32();
    state.mp_finish_timer = reader.read_f32();
    state.mp_finish_active = reader.read_bool();
    for (wope::u32& s : state.standings) {
        s = reader.read_u32();
    }

    const wope::u32 log_count = reader.read_u32();
    if (!reader.ok() || log_count > 512U) {
        return false;
    }
    state.lap_log.resize(log_count);
    for (wope::u32 i = 0U; i < log_count; ++i) {
        auto& entry = state.lap_log[i];
        entry.car_index = reader.read_u32();
        entry.lap_number = reader.read_u32();
        entry.race_position = reader.read_u32();
        entry.lap_time_sec = reader.read_f32();
        entry.total_time_sec = reader.read_f32();
        entry.is_personal_best = reader.read_bool();
        entry.is_overall_best = reader.read_bool();
        entry.is_player = (entry.car_index == state.local_car_index);
    }
    const wope::u32 fire_count = reader.read_u32();
    if (!reader.ok() || fire_count > 64U) {
        return false;
    }
    state.fires.resize(fire_count);
    for (wope::u32 i = 0U; i < fire_count; ++i) {
        auto& f = state.fires[i];
        f.pos = reader.read_vec2();
        f.radius = reader.read_f32();
        f.life = reader.read_f32();
        f.max_life = reader.read_f32();
    }
    const wope::u32 prop_count = reader.read_u32();
    if (!reader.ok() || prop_count > 256U) {
        return false;
    }
    state.destructibles_broken.resize(prop_count);
    for (wope::u32 i = 0U; i < prop_count; ++i) {
        state.destructibles_broken[i] = reader.read_u8();
    }
    reader.read_rng(state.rng);

    for (wope::u32 i = 0U; i < kCarCount; ++i) {
        const entt::entity e = car_entities_[i];
        if (e == entt::null || !registry_.valid(e)) {
            return false;
        }
        auto& tf = registry_.get<wope::components::TransformComponent>(e);
        auto& id = registry_.get<CarIdentityComponent>(e);
        auto& in = registry_.get<CarInputComponent>(e);
        auto& phys = registry_.get<CarPhysicsComponent>(e);
        auto& ai = registry_.get<AIControllerComponent>(e);
        auto& timing = registry_.get<RacerTimingComponent>(e);

        tf.position = reader.read_vec3();
        id.is_human = reader.read_bool();

        in.throttle = reader.read_f32();
        in.brake = reader.read_f32();
        in.steer = reader.read_f32();
        in.ers = reader.read_bool();

        phys.heading = reader.read_f32();
        phys.velocity = reader.read_vec2();
        phys.forward_speed = reader.read_f32();
        phys.lateral_speed = reader.read_f32();
        phys.ers_energy = reader.read_f32();
        phys.ers_active = reader.read_bool();
        phys.slipstream_factor = reader.read_f32();
        phys.collision_radius = reader.read_f32();
        phys.surface = static_cast<SurfaceType>(reader.read_u8());
        phys.drifting = reader.read_bool();
        phys.wrong_way = reader.read_bool();
        phys.hit_cooldown = reader.read_f32();
        phys.max_health = reader.read_f32();
        phys.health = reader.read_f32();
        phys.destroyed = reader.read_bool();
        phys.explosion_timer = reader.read_f32();

        ai.pace = reader.read_f32();
        ai.aggression = reader.read_f32();
        ai.preferred_lane = reader.read_f32();
        ai.lap_pace_variance = reader.read_f32();
        ai.current_lane_offset = reader.read_f32();
        ai.lookahead_target = reader.read_vec2();
        ai.stuck_timer = reader.read_f32();
        ai.recovery_timer = reader.read_f32();
        ai.recovery_steer = reader.read_f32();
        ai.autopilot_enabled = reader.read_bool();

        timing.laps_completed = reader.read_u32();
        timing.next_sector = reader.read_u8();
        timing.prev_spline_s = reader.read_f32();
        timing.curr_spline_s = reader.read_f32();
        timing.current_lap_time = reader.read_f32();
        timing.total_race_time = reader.read_f32();
        timing.best_lap_time = reader.read_f32();
        timing.finish_time = reader.read_f32();
        timing.race_progress = reader.read_f32();
        timing.position = reader.read_u32();
        timing.finished = reader.read_bool();
        timing.dnf = reader.read_bool();
        const wope::u32 lt_count = reader.read_u32();
        if (!reader.ok() || lt_count > 64U) {
            return false;
        }
        timing.lap_times.resize(lt_count);
        for (wope::u32 k = 0U; k < lt_count; ++k) {
            timing.lap_times[k] = reader.read_f32();
        }
    }

    return reader.ok();
}

}  // namespace f1_racer
