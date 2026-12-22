#include "f1_systems.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <entt/entity/registry.hpp>
#include <string>
#include <vector>

#include "f1_art.hpp"
#include "wope/core/events.hpp"
#include "wope/core/log.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/sprite.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/platform/input.hpp"
#include "wope/renderer/bitmap_font.hpp"
#include "wope/renderer/renderer.hpp"

namespace f1_racer {

namespace {

constexpr wope::usize kMaxSkids = 4096U;
constexpr wope::usize kMaxFxParticles = 320U;
constexpr wope::usize kMaxFires = 12U;

struct SurfaceParams {
    wope::f32 max_speed{185.0F};
    wope::f32 accel{175.0F};
    wope::f32 lateral_grip{6.2F};
    wope::f32 drag{0.25F};
};

[[nodiscard]] constexpr SurfaceParams get_surface_params(SurfaceType surface) noexcept {
    switch (surface) {
        case SurfaceType::Asphalt:
            return SurfaceParams{185.0F, 175.0F, 6.2F, 0.25F};
        case SurfaceType::Kerb:
            return SurfaceParams{172.0F, 162.0F, 5.4F, 0.35F};
        case SurfaceType::Gravel:
            return SurfaceParams{92.0F, 98.0F, 3.2F, 1.90F};
        case SurfaceType::Grass:
        case SurfaceType::Barrier:
            return SurfaceParams{112.0F, 115.0F, 3.8F, 1.20F};
    }
    return SurfaceParams{};
}

[[nodiscard]] entt::entity find_race_state_entity(entt::registry& registry) {
    auto view = registry.view<RaceStateComponent>();
    for (auto entity : view) {
        return entity;
    }
    return entt::null;
}

[[nodiscard]] entt::entity find_car_entity(const entt::registry& registry, wope::u32 car_index) {
    auto view = registry.view<const CarIdentityComponent>();
    for (auto entity : view) {
        if (view.get<const CarIdentityComponent>(entity).car_index == car_index) {
            return entity;
        }
    }
    return entt::null;
}

void push_particle(std::vector<SkidParticle>& buf, wope::usize cap, wope::Vec2 pos,
                   wope::Color color, wope::f32 life, wope::u8 size,
                   wope::Vec2 vel = {0.0F, 0.0F}) {
    if (buf.size() >= cap) {
        buf.erase(buf.begin());
    }
    buf.push_back(SkidParticle{
        .pos = pos,
        .vel = vel,
        .color = color,
        .life = life,
        .size = size,
    });
}

void add_skid(RaceStateComponent& state, wope::Vec2 pos, wope::Color color, wope::f32 life,
              wope::u8 size) {
    push_particle(state.skids, kMaxSkids, pos, color, life, size);
}

void add_fx(RaceStateComponent& state, wope::Vec2 pos, wope::Color color, wope::f32 life,
            wope::u8 size, wope::Vec2 vel = {0.0F, 0.0F}) {
    push_particle(state.fx_particles, kMaxFxParticles, pos, color, life, size, vel);
}

void spawn_fire_hazard(RaceStateComponent& state, wope::Vec2 pos, wope::f32 radius,
                       wope::f32 life) {
    if (state.fires.size() >= kMaxFires) {
        state.fires.erase(state.fires.begin());
    }
    state.fires.push_back(FireHazard{
        .pos = pos,
        .radius = radius,
        .life = life,
        .max_life = life,
    });
}

void spawn_prop_debris(RaceStateComponent& state, const DestructiblePropDef& prop,
                       wope::Vec2 car_vel) {
    wope::Color c0{255U, 128U, 24U, 255U};
    wope::Color c1{244U, 246U, 248U, 255U};
    if (prop.kind == 1U) {
        c0 = {224U, 46U, 38U, 255U};
        c1 = {244U, 246U, 248U, 255U};
    } else if (prop.kind == 2U) {
        c0 = {168U, 118U, 64U, 255U};
        c1 = {122U, 82U, 42U, 255U};
    } else if (prop.kind == 3U) {
        c0 = {246U, 224U, 68U, 255U};
        c1 = {236U, 98U, 146U, 255U};
    }
    for (int k = 0; k < 9; ++k) {
        const wope::f32 ang = static_cast<wope::f32>(k) * (kTwoPi / 9.0F) + 0.31F;
        const wope::f32 spd = 24.0F + static_cast<wope::f32>((k * 17) % 38);
        const wope::Vec2 v = car_vel * 0.25F + wope::Vec2{std::cos(ang) * spd, std::sin(ang) * spd};
        add_fx(state, prop.pos, (k & 1) == 0 ? c0 : c1, 0.52F + 0.04F * static_cast<wope::f32>(k),
               (k % 3 == 0) ? 3U : 2U, v);
    }
}

void seed_ambient_birds(RaceStateComponent& state, const TrackData* track,
                        wope::DeterministicRng& rng) {
    state.birds.clear();
    if (track == nullptr || track->samples.empty() || track->total_length <= 50.0F) {
        return;
    }

    // 10 perched ground birds along grass/runoff edges near the racing line so cars flush them.
    for (wope::u32 i = 0U; i < 10U; ++i) {
        const wope::f32 frac =
            (static_cast<wope::f32>(i) + 0.35F + rng.next_unit_f32() * 0.35F) / 10.0F;
        const SplineSample smp = track->sample_at_distance(frac * track->total_length);
        const wope::f32 side = (i & 1U) == 0U ? 1.0F : -1.0F;
        const wope::f32 dist = track->road_half_width + 6.0F + rng.next_unit_f32() * 24.0F;
        state.birds.push_back(AmbientBird{
            .pos = smp.pos + smp.normal * (side * dist),
            .vel = {0.0F, 0.0F},
            .flap_phase = rng.next_unit_f32() * kTwoPi,
            .altitude = 0.0F,
            .peck_timer = rng.next_unit_f32() * 2.5F,
            .state = BirdState::Perched,
            .crossing = false,
            .tint = static_cast<wope::u8>(i % 3U),
        });
    }

    // 4 sky birds crossing the map continuously overhead.
    for (wope::u32 i = 0U; i < 4U; ++i) {
        const wope::f32 px = rng.next_unit_f32() * static_cast<wope::f32>(kTrackWidth);
        const wope::f32 py = rng.next_unit_f32() * static_cast<wope::f32>(kTrackHeight);
        const wope::f32 ang = rng.next_unit_f32() * kTwoPi;
        const wope::f32 spd = 34.0F + rng.next_unit_f32() * 22.0F;
        state.birds.push_back(AmbientBird{
            .pos = {px, py},
            .vel = {std::cos(ang) * spd, std::sin(ang) * spd},
            .flap_phase = rng.next_unit_f32() * kTwoPi,
            .altitude = 12.0F + rng.next_unit_f32() * 6.0F,
            .peck_timer = 0.0F,
            .state = BirdState::Flying,
            .crossing = true,
            .tint = static_cast<wope::u8>(i % 2U),
        });
    }
}

void apply_car_damage(entt::registry& registry, entt::entity entity, CarPhysicsComponent& phys,
                      wope::f32 damage, bool suppress_sfx, wope::EventBus& events) {
    if (phys.destroyed || damage <= 0.0F) {
        return;
    }
    phys.health = std::max(0.0F, phys.health - damage);
    if (phys.health <= 0.0F) {
        phys.health = 0.0F;
        phys.destroyed = true;
        phys.explosion_timer = kExplosionDuration;
        phys.ers_active = false;
        if (auto* timing = registry.try_get<RacerTimingComponent>(entity)) {
            timing->dnf = true;
            timing->finished = false;
        }
        wope::Vec2 burst_pos{0.0F, 0.0F};
        bool has_pos = false;
        if (const auto* tf = registry.try_get<wope::components::TransformComponent>(entity)) {
            burst_pos = {tf->position.x, tf->position.y};
            has_pos = true;
        }
        if (has_pos) {
            const entt::entity state_e = find_race_state_entity(registry);
            if (state_e != entt::null) {
                auto& state = registry.get<RaceStateComponent>(state_e);
                const wope::Vec2 fwd = wope::angle_to_vec2(phys.heading);
                const wope::Vec2 right{-fwd.y, fwd.x};
                spawn_fire_hazard(state, burst_pos, 15.0F, 14.0F);
                spawn_fire_hazard(state, burst_pos + fwd * 11.0F + right * 5.0F, 9.5F, 10.5F);
                spawn_fire_hazard(state, burst_pos - fwd * 10.0F - right * 6.0F, 9.0F, 9.5F);
            }
        }
        if (!suppress_sfx) {
            SfxEvent ev{.id = SfxId::Explosion, .pitch_hint = 1.0F};
            ev.has_pos = has_pos;
            ev.world_pos = burst_pos;
            events.enqueue<SfxEvent>(ev);
        }
    }
}

void draw_filled_circle(wope::Renderer& renderer, wope::Vec2 center, wope::i32 radius,
                        wope::Color color) {
    if (radius <= 0) {
        renderer.draw_point(center, color);
        return;
    }
    const wope::i32 r2 = radius * radius;
    const wope::f32 cx = std::round(center.x);
    const wope::f32 cy = std::round(center.y);
    for (wope::i32 dy = -radius; dy <= radius; ++dy) {
        const wope::i32 rem = r2 - dy * dy;
        if (rem < 0) {
            continue;
        }
        const wope::i32 dx = static_cast<wope::i32>(std::sqrt(static_cast<double>(rem)));
        renderer.draw_rect_filled(
            {cx - static_cast<wope::f32>(dx), cy + static_cast<wope::f32>(dy),
             static_cast<wope::f32>(dx * 2 + 1), 1.0F},
            color);
    }
}

[[nodiscard]] inline wope::u32 anim_tile_hash(wope::u32 x, wope::u32 y) noexcept {
    wope::u32 h = x * 374761393U + y * 668265263U;
    h = (h ^ (h >> 13U)) * 1274126177U;
    return h ^ (h >> 16U);
}

[[nodiscard]] bool is_side_effects_suppressed(entt::registry& registry) {
    const entt::entity state_e = find_race_state_entity(registry);
    if (state_e == entt::null) {
        return false;
    }
    return registry.get<RaceStateComponent>(state_e).suppress_side_effects;
}

struct SortedCarList {
    std::array<entt::entity, kCarCount> data{};
    wope::usize count{0U};

    [[nodiscard]] const entt::entity* begin() const noexcept { return data.data(); }
    [[nodiscard]] const entt::entity* end() const noexcept { return data.data() + count; }
    [[nodiscard]] wope::usize size() const noexcept { return count; }
};

[[nodiscard]] SortedCarList collect_sorted_car_entities(entt::registry& registry) noexcept {
    SortedCarList out{};
    auto view = registry.view<CarIdentityComponent>();
    for (auto e : view) {
        if (out.count < kCarCount) {
            out.data[out.count++] = e;
        }
    }
    std::sort(out.data.begin(), out.data.begin() + static_cast<std::ptrdiff_t>(out.count),
              [&](entt::entity a, entt::entity b) {
                  return registry.get<CarIdentityComponent>(a).car_index <
                         registry.get<CarIdentityComponent>(b).car_index;
              });
    return out;
}

}  // namespace

wope::PlayerInputFrame encode_f1_input(const CarInputComponent& input) noexcept {
    const wope::f32 thr = std::clamp(input.throttle, 0.0F, 1.0F);
    const wope::f32 brk = std::clamp(input.brake, 0.0F, 1.0F);
    wope::PlayerInputFrame frame{};
    frame.move_x = wope::quantize_axis(input.steer);
    frame.move_y = wope::quantize_axis(thr - brk);
    if (thr > 0.05F) {
        frame.buttons = static_cast<wope::u16>(frame.buttons | kInputBtnGas);
    }
    if (brk > 0.05F) {
        frame.buttons = static_cast<wope::u16>(frame.buttons | kInputBtnBrake);
    }
    if (input.ers) {
        frame.buttons = static_cast<wope::u16>(frame.buttons | kInputBtnErs);
    }
    return frame;
}

CarInputComponent decode_f1_input(const wope::PlayerInputFrame& frame) noexcept {
    CarInputComponent out{};
    out.steer = std::clamp(static_cast<wope::f32>(frame.move_x) / 127.0F, -1.0F, 1.0F);
    const bool has_gas = frame.has_button(kInputBtnGas);
    const bool has_brk = frame.has_button(kInputBtnBrake);
    if (has_gas && has_brk) {
        out.throttle = 1.0F;
        out.brake = 1.0F;
    } else if (has_gas) {
        out.throttle = (frame.move_y > 0)
                           ? std::clamp(static_cast<wope::f32>(frame.move_y) / 127.0F, 0.0F, 1.0F)
                           : 1.0F;
        out.brake = 0.0F;
    } else if (has_brk) {
        out.throttle = 0.0F;
        out.brake = (frame.move_y < 0)
                        ? std::clamp(static_cast<wope::f32>(-frame.move_y) / 127.0F, 0.0F, 1.0F)
                        : 1.0F;
    }
    out.ers = frame.has_button(kInputBtnErs);
    if (out.ers) {
        out.throttle = 1.0F;
    }
    return out;
}

wope::PlayerInputFrame sample_local_f1_input(const wope::Input& input) noexcept {
    const bool gas = input.is_key_down(wope::KeyCode::W) ||
                     input.is_key_down(wope::KeyCode::Up) ||
                     input.is_key_down(wope::KeyCode::Space) ||
                     input.is_key_down(wope::KeyCode::Z) ||
                     input.is_gamepad_down(0U, wope::GamepadButton::South);
    const bool brk = input.is_key_down(wope::KeyCode::S) ||
                     input.is_key_down(wope::KeyCode::Down) ||
                     input.is_key_down(wope::KeyCode::X) ||
                     input.is_gamepad_down(0U, wope::GamepadButton::East);
    const bool left = input.is_key_down(wope::KeyCode::A) ||
                      input.is_key_down(wope::KeyCode::Left) ||
                      input.is_gamepad_down(0U, wope::GamepadButton::DPadLeft);
    const bool right = input.is_key_down(wope::KeyCode::D) ||
                       input.is_key_down(wope::KeyCode::Right) ||
                       input.is_gamepad_down(0U, wope::GamepadButton::DPadRight);
    const bool ers = input.is_key_down(wope::KeyCode::LeftShift) ||
                     input.is_key_down(wope::KeyCode::RightShift) ||
                     input.is_key_down(wope::KeyCode::E) ||
                     input.is_gamepad_down(0U, wope::GamepadButton::West) ||
                     input.is_gamepad_down(0U, wope::GamepadButton::RightShoulder);

    const wope::f32 rt = input.gamepad_trigger(0U, true);
    const wope::f32 lt = input.gamepad_trigger(0U, false);
    const wope::Vec2 stick = input.gamepad_left_stick(0U, 0.18F);

    CarInputComponent raw{};
    raw.throttle = (gas || ers) ? 1.0F : std::clamp(rt, 0.0F, 1.0F);
    raw.brake = brk ? 1.0F : std::clamp(lt, 0.0F, 1.0F);
    wope::f32 steer = 0.0F;
    if (left) {
        steer -= 1.0F;
    }
    if (right) {
        steer += 1.0F;
    }
    if (steer == 0.0F && std::abs(stick.x) > 0.0F) {
        steer = std::clamp(stick.x, -1.0F, 1.0F);
    }
    raw.steer = steer;
    raw.ers = ers;
    return encode_f1_input(raw);
}

void sort_race_standings(entt::registry& registry, RaceStateComponent& race_state) {
    struct Entry {
        entt::entity entity{entt::null};
        wope::u32 car_index{0U};
        bool finished{false};
        bool dnf{false};
        wope::f32 finish_time{0.0F};
        wope::f32 race_progress{0.0F};
    };

    std::vector<Entry> entries{};
    entries.reserve(kCarCount);
    auto view = registry.view<CarIdentityComponent, RacerTimingComponent>();
    for (auto entity : view) {
        const auto& id = view.get<CarIdentityComponent>(entity);
        const auto& timing = view.get<RacerTimingComponent>(entity);
        entries.push_back(Entry{
            .entity = entity,
            .car_index = id.car_index,
            .finished = timing.finished,
            .dnf = timing.dnf,
            .finish_time = timing.finish_time,
            .race_progress = timing.race_progress,
        });
    }

    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.finished != b.finished) {
            return a.finished;
        }
        if (a.finished) {
            if (a.finish_time != b.finish_time) {
                return a.finish_time < b.finish_time;
            }
            return a.car_index < b.car_index;
        }
        if (a.dnf != b.dnf) {
            return !a.dnf;
        }
        if (a.race_progress != b.race_progress) {
            return a.race_progress > b.race_progress;
        }
        return a.car_index < b.car_index;
    });

    for (wope::usize i = 0U; i < entries.size(); ++i) {
        const wope::u32 pos = static_cast<wope::u32>(i + 1U);
        registry.get<RacerTimingComponent>(entries[i].entity).position = pos;
        if (i < race_state.standings.size()) {
            race_state.standings[i] = entries[i].car_index;
        }
    }
}

void log_final_leaderboard(const entt::registry& registry, const RaceStateComponent& race_state,
                           const TrackData& track) {
    const auto& roster = get_driver_roster();
    char header[128]{};
    std::snprintf(header, sizeof(header), "=== FINAL CLASSIFICATION: %s (%u LAPS) ===",
                  track.name != nullptr ? track.name : "CIRCUIT", race_state.total_laps);
    wope::Log::write(wope::LogLevel::Info, "F1Results", header);

    wope::f32 leader_time = 0.0F;
    for (wope::u32 slot = 0U; slot < kCarCount; ++slot) {
        const wope::u32 car_idx = race_state.standings[slot];
        const entt::entity e = find_car_entity(registry, car_idx);
        if (e == entt::null || !registry.all_of<RacerTimingComponent>(e)) {
            continue;
        }
        const auto& timing = registry.get<RacerTimingComponent>(e);
        if (slot == 0U && timing.finished) {
            leader_time = timing.finish_time;
        }

        const std::string total_str =
            timing.finished ? format_lap_time(timing.finish_time) : (timing.dnf ? "DNF" : "RACING");
        const std::string gap_str =
            timing.finished
                ? (slot == 0U ? std::string("LEADER")
                              : format_gap_time(std::max(0.0F, timing.finish_time - leader_time)))
                : (timing.dnf ? std::string("DNF") : std::string("RACING"));
        const std::string best_str = format_lap_time(timing.best_lap_time);

        std::string laps_str{};
        for (wope::usize li = 0U; li < timing.lap_times.size(); ++li) {
            if (li > 0U) {
                laps_str += " ";
            }
            laps_str += "L" + std::to_string(li + 1U) + ":" + format_lap_time(timing.lap_times[li]);
        }

        char row[256]{};
        std::snprintf(row, sizeof(row), "P%u %s | TOTAL %s | %s | BEST %s | %s", slot + 1U,
                      roster[car_idx].code, total_str.c_str(), gap_str.c_str(), best_str.c_str(),
                      laps_str.c_str());
        wope::Log::write(wope::LogLevel::Info, "F1Results", row);
    }

    if (race_state.overall_best_lap > 0.0F && race_state.overall_best_car < kCarCount) {
        char fl[128]{};
        std::snprintf(fl, sizeof(fl), "FASTEST LAP: %s L%u %s",
                      roster[race_state.overall_best_car].code, race_state.overall_best_lap_num,
                      format_lap_time(race_state.overall_best_lap).c_str());
        wope::Log::write(wope::LogLevel::Info, "F1Results", fl);
    }
}

void finish_remaining_ai_racers(entt::registry& registry, const TrackData& track,
                                wope::EventBus& events, wope::u32 max_steps) {
    const entt::entity state_e = find_race_state_entity(registry);
    if (state_e == entt::null) {
        return;
    }

    auto ai_view = registry.view<AIControllerComponent, RacerTimingComponent>();
    for (auto entity : ai_view) {
        auto& ai = ai_view.get<AIControllerComponent>(entity);
        ai.autopilot_enabled = true;
    }

    AIRacerSystem ai_sys{&track};
    CarPhysicsSystem phys_sys{&track, events};
    RaceTimingSystem timing_sys{&track, events, state_e};

    constexpr wope::f32 kStepDt = 1.0F / 60.0F;
    for (wope::u32 step = 0U; step < max_steps; ++step) {
        bool all_done = true;
        auto view = registry.view<RacerTimingComponent>();
        for (auto entity : view) {
            const auto& t = view.get<RacerTimingComponent>(entity);
            if (!t.finished && !t.dnf) {
                all_done = false;
                break;
            }
        }
        if (all_done) {
            break;
        }
        ai_sys.update(registry, kStepDt);
        phys_sys.update(registry, kStepDt);
        timing_sys.update(registry, kStepDt);
        events.flush();
    }

    auto& state = registry.get<RaceStateComponent>(state_e);
    auto mark_view = registry.view<RacerTimingComponent>();
    for (auto entity : mark_view) {
        auto& timing = mark_view.get<RacerTimingComponent>(entity);
        if (!timing.finished) {
            timing.dnf = true;
        }
    }

    sort_race_standings(registry, state);
    if (!state.suppress_side_effects && !state.results_logged) {
        state.results_logged = true;
        log_final_leaderboard(registry, state, track);
    }
}

PlayerInputSystem::PlayerInputSystem(const wope::Input& input) : input_(input) {}

void PlayerInputSystem::update(entt::registry& registry, [[maybe_unused]] wope::f32 dt) {
    const wope::PlayerInputFrame sampled = sample_local_f1_input(input_);
    const CarInputComponent decoded = decode_f1_input(sampled);
    auto view =
        registry.view<CarIdentityComponent, CarInputComponent, AIControllerComponent>();
    for (auto entity : view) {
        const auto& id = view.get<CarIdentityComponent>(entity);
        const auto& ai = view.get<AIControllerComponent>(entity);
        if (!id.is_player || ai.autopilot_enabled) {
            continue;
        }
        view.get<CarInputComponent>(entity) = decoded;
    }
}

AIRacerSystem::AIRacerSystem(const TrackData* track) : track_(track) {}

void AIRacerSystem::update(entt::registry& registry, wope::f32 dt) {
    if (track_ == nullptr || track_->samples.empty()) {
        return;
    }

    const auto ordered = collect_sorted_car_entities(registry);

    struct OtherCar {
        entt::entity entity{entt::null};
        wope::Vec2 pos{};
        wope::f32 spline_s{0.0F};
        wope::f32 signed_offset{0.0F};
        wope::f32 forward_speed{0.0F};
    };

    std::array<OtherCar, kCarCount> cars{};
    wope::usize car_count = 0U;
    for (auto e : ordered) {
        if (!registry.all_of<wope::components::TransformComponent, CarPhysicsComponent>(e) ||
            car_count >= kCarCount) {
            continue;
        }
        const auto& tf = registry.get<wope::components::TransformComponent>(e);
        const auto& p_comp = registry.get<CarPhysicsComponent>(e);
        const wope::Vec2 p{tf.position.x, tf.position.y};
        const TrackQueryResult q = track_->sample_at(p);
        cars[car_count++] = OtherCar{
            .entity = e,
            .pos = p,
            .spline_s = q.spline_s,
            .signed_offset = q.signed_offset,
            .forward_speed = p_comp.forward_speed,
        };
    }

    auto wrap_ds = [&](wope::f32 ds) noexcept -> wope::f32 {
        if (ds < -track_->total_length * 0.5F) {
            return ds + track_->total_length;
        }
        if (ds > track_->total_length * 0.5F) {
            return ds - track_->total_length;
        }
        return ds;
    };

    // Maximum cornering speed derived from CarPhysicsSystem yaw rate (2.95 rad/s) and lateral grip.
    auto max_corner_speed = [](wope::f32 abs_curv, wope::f32 pace) noexcept -> wope::f32 {
        if (abs_curv < 0.0022F) {
            return 215.0F;
        }
        // Physical steering-limited speed: v ≈ ω_eff / κ; blend slightly tighter on hairpins.
        const wope::f32 grip_limit = 2.68F / abs_curv;
        const wope::f32 lat_limit = 18.2F / std::sqrt(abs_curv);
        const wope::f32 raw = std::min(grip_limit, lat_limit);
        return std::clamp(raw * std::clamp(pace, 0.85F, 1.04F), 64.0F, 215.0F);
    };

    for (auto entity : ordered) {
        if (!registry.all_of<wope::components::TransformComponent, CarIdentityComponent,
                             CarInputComponent, CarPhysicsComponent, AIControllerComponent>(
                entity)) {
            continue;
        }
        const auto& id = registry.get<CarIdentityComponent>(entity);
        auto& ai = registry.get<AIControllerComponent>(entity);
        if ((id.is_human || id.is_player) && !ai.autopilot_enabled) {
            continue;
        }

        const auto& tf = registry.get<wope::components::TransformComponent>(entity);
        const auto& phys = registry.get<CarPhysicsComponent>(entity);
        auto& input = registry.get<CarInputComponent>(entity);
        if (phys.destroyed) {
            input.throttle = 0.0F;
            input.brake = 0.0F;
            input.steer = 0.0F;
            input.ers = false;
            continue;
        }

        const wope::Vec2 pos{tf.position.x, tf.position.y};
        const TrackQueryResult q = track_->sample_at(pos);
        const wope::f32 speed = std::max(0.0F, phys.forward_speed);

        // Stuck-car reverse recovery.
        if (ai.recovery_timer > 0.0F) {
            ai.recovery_timer = std::max(0.0F, ai.recovery_timer - dt);
            input.throttle = 0.0F;
            input.brake = 1.0F;
            input.steer = ai.recovery_steer;
            input.ers = false;
            continue;
        }

        if (phys.forward_speed < 18.0F && phys.surface != SurfaceType::Asphalt) {
            ai.stuck_timer += dt * 1.4F;
        } else if (phys.forward_speed < 14.0F) {
            ai.stuck_timer += dt;
        } else {
            ai.stuck_timer = std::max(0.0F, ai.stuck_timer - dt * 1.5F);
        }
        if (ai.stuck_timer > 0.90F) {
            ai.stuck_timer = 0.0F;
            ai.recovery_timer = 0.65F;
            ai.recovery_steer = q.signed_offset >= 0.0F ? -1.0F : 1.0F;
            continue;
        }

        // Tighter, speed-adaptive lookahead for crisp turn-in and apex clipping.
        const wope::f32 look_dist = std::clamp(24.0F + speed * 0.17F, 24.0F, 52.0F);
        const SplineSample look = track_->sample_at_distance(q.spline_s + look_dist);

        // Sample curvature profile ahead for kinematic braking distance & outside-in-outside line.
        const wope::f32 near_curv =
            track_->sample_at_distance(q.spline_s + 14.0F).curvature * 0.5F +
            track_->sample_at_distance(q.spline_s + 26.0F).curvature * 0.5F;
        const wope::f32 mid_curv =
            track_->sample_at_distance(q.spline_s + 44.0F).curvature * 0.5F +
            track_->sample_at_distance(q.spline_s + 64.0F).curvature * 0.5F;
        const wope::f32 far_curv =
            track_->sample_at_distance(q.spline_s + 86.0F).curvature * 0.5F +
            track_->sample_at_distance(q.spline_s + 114.0F).curvature * 0.5F;

        const wope::f32 effective_pace = ai.pace * ai.lap_pace_variance;
        const std::array<wope::f32, 9> probe_dists = {
            8.0F, 20.0F, 34.0F, 50.0F, 68.0F, 88.0F, 110.0F, 134.0F, 160.0F};
        // Braking capability in physics is 250 px/s² plus drag; use 225 px/s² for late trail-braking.
        constexpr wope::f32 kBrakeDecel = 225.0F;
        wope::f32 immediate_curv = std::abs(track_->sample_at_distance(q.spline_s + 10.0F).curvature);
        wope::f32 target_speed = 185.0F + (phys.ers_energy > 0.14F ? 28.0F : 0.0F) +
                                 phys.slipstream_factor * 14.0F;
        target_speed *= std::clamp(effective_pace, 0.88F, 1.04F);

        for (const wope::f32 dist : probe_dists) {
            const wope::f32 c = std::abs(track_->sample_at_distance(q.spline_s + dist).curvature);
            if (dist <= 34.0F && c > immediate_curv) {
                immediate_curv = c;
            }
            const wope::f32 v_corner = max_corner_speed(c, effective_pace);
            const wope::f32 brake_dist = std::max(0.0F, dist - 8.0F);
            const wope::f32 v_allowed = std::sqrt(v_corner * v_corner + 2.0F * kBrakeDecel * brake_dist);
            if (v_allowed < target_speed) {
                target_speed = v_allowed;
            }
        }

        // Outside-In-Outside racing line: swing wide on entry, clip the inside apex kerb.
        const wope::f32 lane_limit = std::max(4.0F, track_->road_half_width - 5.5F);
        wope::f32 desired_lane = ai.preferred_lane * lane_limit * 0.28F;
        const wope::f32 abs_near = std::abs(near_curv);
        const wope::f32 abs_mid = std::abs(mid_curv);
        const wope::f32 abs_far = std::abs(far_curv);
        const wope::f32 apex_weight = std::max(abs_near, abs_mid);

        if (apex_weight > 0.004F) {
            // Approaching or inside a corner: bias hard toward the inside apex.
            const wope::f32 ref_c = abs_mid > abs_near ? mid_curv : near_curv;
            const wope::f32 sign = ref_c >= 0.0F ? 1.0F : -1.0F;
            const wope::f32 apex_mag = std::clamp(apex_weight * 48.0F, 0.25F, 0.90F);
            desired_lane = sign * lane_limit * apex_mag;
        } else if (abs_far > 0.008F) {
            // Straight heading into a corner: open the entry by drifting to the outside edge.
            const wope::f32 sign = far_curv >= 0.0F ? -1.0F : 1.0F;
            const wope::f32 entry_mag = std::clamp(abs_far * 34.0F, 0.25F, 0.78F);
            desired_lane = sign * lane_limit * entry_mag;
        }

        // Traffic awareness: slipstream tow while closing, then pick the cleanest passing side.
        wope::f32 traffic_lane = 0.0F;
        bool has_traffic_lane = false;
        wope::f32 nearest_ahead = 999.0F;
        wope::f32 nearest_behind = 999.0F;
        wope::f32 pursuer_offset = 0.0F;
        bool towing = false;
        for (wope::usize oi = 0U; oi < car_count; ++oi) {
            const auto& other = cars[oi];
            if (other.entity == entity) {
                continue;
            }
            const wope::f32 ds = wrap_ds(other.spline_s - q.spline_s);
            const wope::f32 lat_gap = std::abs(other.signed_offset - q.signed_offset);

            if (ds > 26.0F && ds < 68.0F && lat_gap < 15.0F && immediate_curv < 0.012F &&
                other.forward_speed >= speed - 18.0F) {
                // Draft behind the car ahead to gain slipstream speed.
                if (ds < nearest_ahead) {
                    nearest_ahead = ds;
                    traffic_lane = other.signed_offset;
                    has_traffic_lane = true;
                    towing = true;
                }
            } else if (ds > 3.5F && ds <= 30.0F && ds < nearest_ahead && lat_gap < 16.5F) {
                nearest_ahead = ds;
                towing = false;
                // Evaluate clearance on both left and right sides of the car ahead.
                const wope::f32 left_room = lane_limit + other.signed_offset;
                const wope::f32 right_room = lane_limit - other.signed_offset;
                bool left_blocked = false;
                bool right_blocked = false;
                for (wope::usize bj = 0U; bj < car_count; ++bj) {
                    const auto& blocker = cars[bj];
                    if (blocker.entity == entity || blocker.entity == other.entity) {
                        continue;
                    }
                    const wope::f32 bds = wrap_ds(blocker.spline_s - q.spline_s);
                    if (bds > -6.0F && bds < 32.0F) {
                        if (blocker.signed_offset < other.signed_offset - 4.0F) {
                            left_blocked = true;
                        } else if (blocker.signed_offset > other.signed_offset + 4.0F) {
                            right_blocked = true;
                        }
                    }
                }

                const wope::f32 inside_sign = mid_curv > 0.004F ? 1.0F : (mid_curv < -0.004F ? -1.0F : 0.0F);
                const wope::f32 left_score =
                    (left_blocked ? -50.0F : left_room) + (inside_sign < 0.0F ? 6.0F : 0.0F);
                const wope::f32 right_score =
                    (right_blocked ? -50.0F : right_room) + (inside_sign > 0.0F ? 6.0F : 0.0F);

                if (right_score >= left_score) {
                    traffic_lane = std::min(lane_limit, other.signed_offset + 17.5F);
                } else {
                    traffic_lane = std::max(-lane_limit, other.signed_offset - 17.5F);
                }
                has_traffic_lane = true;
            } else if (ds < -6.0F && ds > -32.0F && -ds < nearest_behind &&
                       immediate_curv < 0.008F && ai.aggression > 0.65F) {
                nearest_behind = -ds;
                pursuer_offset = other.signed_offset;
            }
        }

        if (has_traffic_lane) {
            desired_lane = traffic_lane;
        } else if (nearest_behind < 32.0F) {
            // Subtle defensive move toward the inside/line of a close pursuer on straights.
            desired_lane = std::clamp(desired_lane * 0.55F + pursuer_offset * 0.45F,
                                      -lane_limit * 0.75F, lane_limit * 0.75F);
        }

        desired_lane = std::clamp(desired_lane, -lane_limit, lane_limit);
        const wope::f32 lane_rate = has_traffic_lane ? (towing ? 6.0F : 8.5F) : 5.6F;
        ai.current_lane_offset += (desired_lane - ai.current_lane_offset) * std::min(1.0F, dt * lane_rate);

        const wope::Vec2 target = look.pos + look.normal * ai.current_lane_offset;
        ai.lookahead_target = target;

        const wope::Vec2 to_target = target - pos;
        const wope::f32 target_angle = std::atan2(to_target.y, to_target.x);
        const wope::f32 angle_err = wrap_angle(target_angle - phys.heading);

        input.steer = std::clamp(angle_err * 3.45F, -1.0F, 1.0F);

        // Mild speed trim only for large heading corrections so corners stay fast.
        const wope::f32 turn_penalty = std::clamp(1.0F - std::max(0.0F, std::abs(angle_err) - 0.12F) * 0.22F,
                                                  0.72F, 1.0F);
        target_speed = std::clamp(target_speed * turn_penalty, 62.0F, 215.0F);

        if (phys.forward_speed > target_speed + 6.0F) {
            input.throttle = 0.0F;
            input.brake = std::clamp((phys.forward_speed - target_speed) / 28.0F, 0.35F, 1.0F);
        } else if (phys.forward_speed > target_speed + 1.0F) {
            input.throttle = 0.35F;
            input.brake = 0.0F;
        } else {
            input.throttle = std::abs(angle_err) > 1.05F ? 0.72F : 1.0F;
            input.brake = 0.0F;
        }

        // Deploy ERS aggressively on corner exits, straights, and overtaking moves.
        const bool straight_enough = immediate_curv < 0.0075F && std::abs(angle_err) < 0.24F;
        const bool corner_exit_boost = immediate_curv < 0.0115F && speed < 172.0F &&
                                       target_speed > speed + 14.0F && std::abs(angle_err) < 0.26F;
        const bool overtaking_boost = (has_traffic_lane || phys.slipstream_factor > 0.05F) &&
                                      immediate_curv < 0.010F && std::abs(angle_err) < 0.26F;
        input.ers = (phys.surface == SurfaceType::Asphalt && input.throttle > 0.75F &&
                     phys.ers_energy > 0.14F &&
                     (straight_enough || corner_exit_boost || overtaking_boost));
    }
}

CarPhysicsSystem::CarPhysicsSystem(const TrackData* track, wope::EventBus& events)
    : track_(track), events_(events) {}

void CarPhysicsSystem::update(entt::registry& registry, wope::f32 dt) {
    if (track_ == nullptr || track_->samples.empty() || dt <= 0.0F) {
        return;
    }

    const bool suppress_sfx = is_side_effects_suppressed(registry);
    const auto ordered = collect_sorted_car_entities(registry);

    struct CarState {
        entt::entity entity{entt::null};
        wope::Vec2 pos{};
        wope::Vec2 fwd{};
        bool is_player{false};
    };

    std::array<CarState, kCarCount> snapshot{};
    wope::usize snapshot_count = 0U;
    for (auto e : ordered) {
        if (!registry.all_of<wope::components::TransformComponent, CarPhysicsComponent,
                             CarIdentityComponent>(e) ||
            snapshot_count >= kCarCount) {
            continue;
        }
        const auto& tf = registry.get<wope::components::TransformComponent>(e);
        const auto& phys = registry.get<CarPhysicsComponent>(e);
        const auto& id = registry.get<CarIdentityComponent>(e);
        snapshot[snapshot_count++] = CarState{
            .entity = e,
            .pos = {tf.position.x, tf.position.y},
            .fwd = wope::angle_to_vec2(phys.heading),
            .is_player = id.is_player,
        };
    }

    SortedCarList entities{};

    for (auto entity : ordered) {
        if (!registry.all_of<wope::components::TransformComponent, CarIdentityComponent,
                             CarInputComponent, CarPhysicsComponent>(entity)) {
            continue;
        }
        if (entities.count < kCarCount) {
            entities.data[entities.count++] = entity;
        }
        auto& tf = registry.get<wope::components::TransformComponent>(entity);
        const auto& id = registry.get<CarIdentityComponent>(entity);
        const auto& input = registry.get<CarInputComponent>(entity);
        auto& phys = registry.get<CarPhysicsComponent>(entity);

        phys.hit_cooldown = std::max(0.0F, phys.hit_cooldown - dt);
        phys.kerb_sfx_cooldown = std::max(0.0F, phys.kerb_sfx_cooldown - dt);
        phys.ers_sfx_cooldown = std::max(0.0F, phys.ers_sfx_cooldown - dt);
        phys.explosion_timer = std::max(0.0F, phys.explosion_timer - dt);

        if (phys.destroyed) {
            phys.ers_active = false;
            phys.drifting = false;
            phys.slipstream_factor = 0.0F;
            const wope::f32 stop_damp = std::exp(-5.0F * dt);
            phys.velocity = phys.velocity * stop_damp;
            if (wope::length(phys.velocity) < 1.5F) {
                phys.velocity = {0.0F, 0.0F};
            }
            const wope::Vec2 dfwd = wope::angle_to_vec2(phys.heading);
            const wope::Vec2 dright{-dfwd.y, dfwd.x};
            phys.forward_speed = wope::dot(phys.velocity, dfwd);
            phys.lateral_speed = wope::dot(phys.velocity, dright);
            wope::Vec2 next_pos = wope::Vec2{tf.position.x, tf.position.y} + phys.velocity * dt;
            next_pos.x = std::clamp(next_pos.x, phys.collision_radius,
                                    static_cast<wope::f32>(kTrackWidth) - phys.collision_radius);
            next_pos.y = std::clamp(next_pos.y, phys.collision_radius,
                                    static_cast<wope::f32>(kTrackHeight) - phys.collision_radius);
            tf.position.x = next_pos.x;
            tf.position.y = next_pos.y;
            continue;
        }

        const wope::Vec2 pos{tf.position.x, tf.position.y};
        const TrackQueryResult q = track_->sample_at(pos);
        phys.surface = q.surface;

        const SurfaceParams surf = get_surface_params(q.surface);
        wope::Vec2 fwd = wope::angle_to_vec2(phys.heading);
        wope::Vec2 right{-fwd.y, fwd.x};

        // Slipstream drafting check.
        wope::f32 slipstream = 0.0F;
        for (wope::usize si = 0U; si < snapshot_count; ++si) {
            const auto& other = snapshot[si];
            if (other.entity == entity) {
                continue;
            }
            const wope::Vec2 delta = other.pos - pos;
            const wope::f32 d = wope::length(delta);
            if (d >= 20.0F && d <= 72.0F) {
                const wope::f32 align = wope::dot(delta / d, fwd);
                if (align >= 0.951F) {
                    slipstream = std::max(slipstream, 1.0F - (d - 20.0F) / 52.0F);
                }
            }
        }
        phys.slipstream_factor = slipstream;

        // Holding ERS boost implies full throttle so players never need to press both gas and ERS.
        const wope::f32 effective_throttle = input.ers ? 1.0F : input.throttle;

        // ERS boost energy & recharge.
        const bool want_ers = input.ers && effective_throttle > 0.2F && phys.ers_energy > 0.05F;
        if (want_ers) {
            const bool just_activated = !phys.ers_active;
            phys.ers_active = true;
            phys.ers_energy = std::max(0.0F, phys.ers_energy - 0.42F * dt);
            if (!suppress_sfx && id.is_player && just_activated && phys.ers_sfx_cooldown <= 0.0F) {
                phys.ers_sfx_cooldown = 0.45F;
                events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::ErsBoost, .pitch_hint = 1.0F});
            }
        } else {
            phys.ers_active = false;
            const wope::f32 recharge = 0.10F + input.brake * 0.28F;
            phys.ers_energy = std::min(1.0F, phys.ers_energy + recharge * dt);
        }

        // Decompose velocity into forward & lateral components.
        wope::f32 v_fwd = wope::dot(phys.velocity, fwd);
        wope::f32 v_lat = wope::dot(phys.velocity, right);

        const wope::f32 max_speed =
            surf.max_speed + (phys.ers_active ? 30.0F : 0.0F) + slipstream * 14.0F;
        const wope::f32 accel_power =
            surf.accel * (phys.ers_active ? 1.38F : 1.0F) + slipstream * 22.0F;

        if (effective_throttle > 0.0F) {
            v_fwd += effective_throttle * accel_power * dt;
        }
        if (input.brake > 0.0F) {
            if (v_fwd > 4.0F) {
                v_fwd = std::max(0.0F, v_fwd - input.brake * 250.0F * dt);
            } else {
                v_fwd = std::max(-55.0F, v_fwd - input.brake * 70.0F * dt);
            }
        }

        // Aerodynamic & surface drag.
        const wope::f32 drag_factor = std::exp(-surf.drag * dt);
        v_fwd *= drag_factor;
        if (v_fwd > max_speed) {
            v_fwd += (max_speed - v_fwd) * std::min(1.0F, dt * 3.8F);
        }

        // Speed-scaled steering.
        const wope::f32 speed_abs = std::abs(v_fwd);
        const wope::f32 low_speed_scale = std::clamp(speed_abs / 35.0F, 0.0F, 1.0F);
        const wope::f32 high_speed_damp = 1.0F - 0.18F * std::clamp(speed_abs / 210.0F, 0.0F, 1.0F);
        const wope::f32 rev_sign = v_fwd < -4.0F ? -1.0F : 1.0F;
        phys.heading = wrap_angle(phys.heading +
                                  input.steer * 2.95F * low_speed_scale * high_speed_damp *
                                      rev_sign * dt);

        // Rotate car frame and damp lateral slip for crisp F1 grip with subtle drift.
        fwd = wope::angle_to_vec2(phys.heading);
        right = wope::Vec2{-fwd.y, fwd.x};
        const wope::f32 old_lat = v_lat;
        v_lat *= std::exp(-surf.lateral_grip * dt);

        phys.forward_speed = v_fwd;
        phys.lateral_speed = v_lat;
        phys.velocity = fwd * v_fwd + right * v_lat;
        phys.drifting = std::abs(old_lat) > 22.0F && speed_abs > 55.0F;
        phys.wrong_way = wope::dot(fwd, q.tangent) < -0.35F && speed_abs > 20.0F;

        if (!suppress_sfx && id.is_player && q.surface == SurfaceType::Kerb && speed_abs > 55.0F &&
            phys.kerb_sfx_cooldown <= 0.0F) {
            phys.kerb_sfx_cooldown = 0.09F;
            events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::KerbRumble, .pitch_hint = 1.0F});
        }

        // Integrate position and enforce barrier wall containment.
        wope::Vec2 next_pos = pos + phys.velocity * dt;
        const TrackQueryResult next_q = track_->sample_at(next_pos);
        const wope::f32 max_off = std::max(8.0F, next_q.corridor_half_width - phys.collision_radius);
        if (std::abs(next_q.signed_offset) > max_off) {
            const wope::f32 sign = next_q.signed_offset >= 0.0F ? 1.0F : -1.0F;
            const wope::f32 push = max_off - std::abs(next_q.signed_offset);
            next_pos += next_q.normal * (sign * push);

            const wope::f32 out_v = wope::dot(phys.velocity, next_q.normal) * sign;
            if (out_v > 0.0F) {
                const wope::f32 tan_v = wope::dot(phys.velocity, next_q.tangent);
                phys.velocity = next_q.tangent * (tan_v * 0.80F) - next_q.normal * (sign * out_v * 0.15F);
                phys.forward_speed = wope::dot(phys.velocity, fwd);
                phys.lateral_speed = wope::dot(phys.velocity, right);

                if (out_v > 24.0F && phys.hit_cooldown <= 0.0F) {
                    phys.hit_cooldown = 0.22F;
                    if (!suppress_sfx && id.is_player) {
                        events_.enqueue<SfxEvent>(
                            SfxEvent{.id = SfxId::Collision, .pitch_hint = 0.9F});
                    }
                    if (out_v > 36.0F) {
                        const wope::f32 dmg = std::clamp((out_v - 30.0F) * 0.36F, 5.0F, 36.0F);
                        apply_car_damage(registry, entity, phys, dmg, suppress_sfx, events_);
                    }
                }
            }
        }

        next_pos.x = std::clamp(next_pos.x, phys.collision_radius,
                                static_cast<wope::f32>(kTrackWidth) - phys.collision_radius);
        next_pos.y = std::clamp(next_pos.y, phys.collision_radius,
                                static_cast<wope::f32>(kTrackHeight) - phys.collision_radius);
        tf.position.x = next_pos.x;
        tf.position.y = next_pos.y;
    }

    // Pairwise circle-circle car-to-car collision separation and elastic bounce (canonical order).
    for (wope::usize i = 0U; i < entities.size(); ++i) {
        for (wope::usize j = i + 1U; j < entities.size(); ++j) {
            auto& tfa = registry.get<wope::components::TransformComponent>(entities.data[i]);
            auto& tfb = registry.get<wope::components::TransformComponent>(entities.data[j]);
            auto& pa = registry.get<CarPhysicsComponent>(entities.data[i]);
            auto& pb = registry.get<CarPhysicsComponent>(entities.data[j]);
            const auto& ida = registry.get<CarIdentityComponent>(entities.data[i]);
            const auto& idb = registry.get<CarIdentityComponent>(entities.data[j]);

            const wope::Vec2 pa_pos{tfa.position.x, tfa.position.y};
            const wope::Vec2 pb_pos{tfb.position.x, tfb.position.y};
            wope::Vec2 delta = pb_pos - pa_pos;
            wope::f32 d = wope::length(delta);
            const wope::f32 min_d = pa.collision_radius + pb.collision_radius;
            if (d >= min_d) {
                continue;
            }
            if (d < 0.001F) {
                delta = {1.0F, 0.0F};
                d = 1.0F;
            }
            const wope::Vec2 n = delta / d;
            const wope::f32 overlap = (min_d - d) * 0.5F;
            tfa.position.x -= n.x * overlap;
            tfa.position.y -= n.y * overlap;
            tfb.position.x += n.x * overlap;
            tfb.position.y += n.y * overlap;

            const wope::Vec2 rel_v = pb.velocity - pa.velocity;
            const wope::f32 sep_v = wope::dot(rel_v, n);
            if (sep_v < 0.0F) {
                const wope::f32 impulse = -(1.0F + 0.35F) * sep_v * 0.5F;
                pa.velocity -= n * impulse;
                pb.velocity += n * impulse;
                const wope::Vec2 fa = wope::angle_to_vec2(pa.heading);
                const wope::Vec2 fb = wope::angle_to_vec2(pb.heading);
                pa.forward_speed = wope::dot(pa.velocity, fa);
                pb.forward_speed = wope::dot(pb.velocity, fb);

                if (std::abs(sep_v) > 24.0F && pa.hit_cooldown <= 0.0F && pb.hit_cooldown <= 0.0F) {
                    pa.hit_cooldown = 0.22F;
                    pb.hit_cooldown = 0.22F;
                    if (!suppress_sfx && (ida.is_player || idb.is_player)) {
                        events_.enqueue<SfxEvent>(
                            SfxEvent{.id = SfxId::Collision, .pitch_hint = 1.15F});
                    }
                    if (std::abs(sep_v) > 32.0F) {
                        const wope::f32 dmg =
                            std::clamp((std::abs(sep_v) - 26.0F) * 0.32F, 4.0F, 28.0F);
                        apply_car_damage(registry, entities.data[i], pa, dmg, suppress_sfx, events_);
                        apply_car_damage(registry, entities.data[j], pb, dmg, suppress_sfx, events_);
                    }
                }
            }
        }
    }

    // Lingering fire hazards & destructible trackside props (canonical order, deterministic).
    const entt::entity state_e = find_race_state_entity(registry);
    if (state_e != entt::null) {
        auto& state = registry.get<RaceStateComponent>(state_e);

        for (auto it = state.fires.begin(); it != state.fires.end();) {
            it->life -= dt;
            if (it->life <= 0.0F) {
                it = state.fires.erase(it);
            } else {
                ++it;
            }
        }

        struct FireSnap {
            wope::Vec2 pos{};
            wope::f32 radius{0.0F};
        };
        std::array<FireSnap, kMaxFires> fire_snaps{};
        const wope::usize fire_count = std::min(state.fires.size(), kMaxFires);
        for (wope::usize fi = 0U; fi < fire_count; ++fi) {
            fire_snaps[fi] = FireSnap{.pos = state.fires[fi].pos, .radius = state.fires[fi].radius};
        }
        if (fire_count > 0U) {
            for (auto e : entities) {
                auto& phys = registry.get<CarPhysicsComponent>(e);
                if (phys.destroyed) {
                    continue;
                }
                const auto& tf = registry.get<wope::components::TransformComponent>(e);
                const wope::Vec2 cpos{tf.position.x, tf.position.y};
                bool burning = false;
                for (wope::usize fi = 0U; fi < fire_count; ++fi) {
                    const wope::f32 hit_r = fire_snaps[fi].radius + phys.collision_radius;
                    if (wope::distance_sq(cpos, fire_snaps[fi].pos) <= hit_r * hit_r) {
                        burning = true;
                        break;
                    }
                }
                if (burning) {
                    apply_car_damage(registry, e, phys, 22.0F * dt, suppress_sfx, events_);
                }
            }
        }

        const wope::usize prop_count = track_->destructibles.size();
        if (prop_count > 0U) {
            if (state.destructibles_broken.size() != prop_count) {
                state.destructibles_broken.assign(prop_count, 0U);
            }
            for (auto e : entities) {
                auto& phys = registry.get<CarPhysicsComponent>(e);
                if (phys.destroyed) {
                    continue;
                }
                const auto& tf = registry.get<wope::components::TransformComponent>(e);
                const wope::Vec2 cpos{tf.position.x, tf.position.y};
                for (wope::usize pi = 0U; pi < prop_count; ++pi) {
                    if (state.destructibles_broken[pi] != 0U) {
                        continue;
                    }
                    const auto& prop = track_->destructibles[pi];
                    const wope::f32 hit_r = prop.radius + phys.collision_radius;
                    if (wope::distance_sq(cpos, prop.pos) <= hit_r * hit_r) {
                        state.destructibles_broken[pi] = 1U;
                        phys.velocity = phys.velocity * 0.96F;
                        const wope::Vec2 fwd = wope::angle_to_vec2(phys.heading);
                        phys.forward_speed = wope::dot(phys.velocity, fwd);
                        if (!suppress_sfx) {
                            spawn_prop_debris(state, prop, phys.velocity);
                            events_.enqueue<SfxEvent>(SfxEvent{
                                .id = SfxId::PropBreak,
                                .pitch_hint = prop.kind == 2U ? 0.85F : 1.1F,
                                .has_pos = true,
                                .world_pos = prop.pos,
                            });
                        }
                    }
                }
            }
        }
    }
}

RaceTimingSystem::RaceTimingSystem(const TrackData* track, wope::EventBus& events,
                                   entt::entity state_entity)
    : track_(track), events_(events), state_entity_(state_entity) {}

void RaceTimingSystem::update(entt::registry& registry, wope::f32 dt) {
    if (track_ == nullptr || track_->total_length <= 1.0F || state_entity_ == entt::null ||
        !registry.valid(state_entity_)) {
        return;
    }

    auto& race_state = registry.get<RaceStateComponent>(state_entity_);
    const bool suppress = race_state.suppress_side_effects;
    race_state.race_clock += dt;
    if (race_state.player_banner_timer > 0.0F) {
        race_state.player_banner_timer = std::max(0.0F, race_state.player_banner_timer - dt);
    }

    const wope::f32 L = track_->total_length;
    const auto& roster = get_driver_roster();
    const auto ordered = collect_sorted_car_entities(registry);

    for (auto entity : ordered) {
        if (!registry.all_of<wope::components::TransformComponent, CarIdentityComponent,
                             RacerTimingComponent>(entity)) {
            continue;
        }
        const auto& tf = registry.get<wope::components::TransformComponent>(entity);
        const auto& id = registry.get<CarIdentityComponent>(entity);
        auto& timing = registry.get<RacerTimingComponent>(entity);

        if (timing.finished || timing.dnf) {
            continue;
        }

        const wope::f32 prev_s = timing.curr_spline_s;
        const wope::f32 curr_s = track_->sample_at({tf.position.x, tf.position.y}).spline_s;
        timing.prev_spline_s = prev_s;
        timing.curr_spline_s = curr_s;

        timing.current_lap_time += dt;
        timing.total_race_time += dt;

        // Ordered anti-cheat sector progression: 1 -> 2 -> 3 -> finish line wrap.
        if (timing.next_sector == 1U && curr_s >= 0.25F * L && curr_s <= 0.58F * L) {
            timing.next_sector = 2U;
        } else if (timing.next_sector == 2U && curr_s >= 0.58F * L && curr_s <= 0.90F * L) {
            timing.next_sector = 3U;
        } else if (timing.next_sector == 3U && prev_s >= 0.78F * L && curr_s < 0.22F * L) {
            const wope::f32 dist_to_line = std::max(0.0F, L - prev_s);
            const wope::f32 span = dist_to_line + curr_s;
            const wope::f32 frac = span > 0.001F ? std::clamp(dist_to_line / span, 0.0F, 1.0F) : 1.0F;
            const wope::f32 rem_dt = dt * (1.0F - frac);

            const wope::f32 exact_lap_time = std::max(0.01F, timing.current_lap_time - rem_dt);
            const wope::f32 exact_total_time = std::max(0.01F, timing.total_race_time - rem_dt);

            ++timing.laps_completed;
            timing.next_sector = 1U;
            timing.current_lap_time = rem_dt;
            timing.lap_times.push_back(exact_lap_time);

            const bool is_pb =
                timing.best_lap_time <= 0.0F || exact_lap_time < timing.best_lap_time;
            if (is_pb) {
                timing.best_lap_time = exact_lap_time;
            }

            const bool is_overall_best =
                race_state.overall_best_lap <= 0.0F || exact_lap_time < race_state.overall_best_lap;
            if (is_overall_best) {
                race_state.overall_best_lap = exact_lap_time;
                race_state.overall_best_car = id.car_index;
                race_state.overall_best_lap_num = timing.laps_completed;
            }

            const LapLogEntry entry{
                .car_index = id.car_index,
                .lap_number = timing.laps_completed,
                .race_position = timing.position,
                .lap_time_sec = exact_lap_time,
                .total_time_sec = exact_total_time,
                .is_player = id.is_player,
                .is_personal_best = is_pb,
                .is_overall_best = is_overall_best,
            };
            race_state.lap_log.push_back(entry);

            if (!suppress) {
                if (!race_state.is_multiplayer) {
                    const char* tag = is_overall_best ? " [FASTEST LAP]" : (is_pb ? " [PB]" : "");
                    char msg[160]{};
                    std::snprintf(msg, sizeof(msg), "%s LAP %u/%u: %s (TOTAL %s)%s",
                                  roster[id.car_index].code, timing.laps_completed,
                                  race_state.total_laps, format_lap_time(exact_lap_time).c_str(),
                                  format_lap_time(exact_total_time).c_str(), tag);
                    wope::Log::write(wope::LogLevel::Info, "F1Timing", msg);
                }

                events_.enqueue<LapCompletedEvent>(LapCompletedEvent{.entry = entry});

                if (id.is_player) {
                    race_state.player_banner_timer = 2.4F;
                    if (is_overall_best) {
                        race_state.player_banner_text =
                            "FASTEST LAP " + format_lap_time(exact_lap_time);
                        race_state.player_banner_color = {216U, 96U, 255U, 255U};
                        events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::FastestLap});
                    } else if (is_pb) {
                        race_state.player_banner_text =
                            "PERSONAL BEST " + format_lap_time(exact_lap_time);
                        race_state.player_banner_color = {68U, 228U, 120U, 255U};
                        events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::LapComplete});
                    } else {
                        race_state.player_banner_text =
                            "LAP " + std::to_string(timing.laps_completed) + " " +
                            format_lap_time(exact_lap_time);
                        race_state.player_banner_color = {244U, 246U, 248U, 255U};
                        events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::LapComplete});
                    }
                } else if (is_overall_best) {
                    events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::FastestLap});
                }
            }

            if (timing.laps_completed >= race_state.total_laps) {
                timing.finished = true;
                timing.finish_time = exact_total_time;
                timing.race_progress = static_cast<wope::f32>(race_state.total_laps) * L + 100.0F;

                if (!suppress) {
                    if (!race_state.is_multiplayer) {
                        char fmsg[160]{};
                        std::snprintf(fmsg, sizeof(fmsg), "%s FINISHED RACE IN %s",
                                      roster[id.car_index].code,
                                      format_lap_time(exact_total_time).c_str());
                        wope::Log::write(wope::LogLevel::Info, "F1Timing", fmsg);
                    }

                    if (id.is_player) {
                        events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::CheckeredFlag});
                    }
                    events_.enqueue<RaceFinishedEvent>(RaceFinishedEvent{
                        .car_index = id.car_index,
                        .position = timing.position,
                        .finish_time = exact_total_time,
                        .is_player = id.is_player,
                    });
                }
                continue;
            }
        }

        // Compute monotonic progress (pre-start grid slot behind s=0 stays negative on Lap 0).
        wope::f32 eff_s = curr_s;
        if (timing.laps_completed == 0U && timing.next_sector == 1U && curr_s > 0.75F * L) {
            eff_s = curr_s - L;
        }
        timing.race_progress = static_cast<wope::f32>(timing.laps_completed) * L + eff_s;
    }

    sort_race_standings(registry, race_state);
}

CarVisualSyncSystem::CarVisualSyncSystem(entt::entity state_entity, entt::entity camera_entity)
    : state_entity_(state_entity), camera_entity_(camera_entity) {}

void CarVisualSyncSystem::update(entt::registry& registry, wope::f32 dt) {
    if (state_entity_ == entt::null || !registry.valid(state_entity_)) {
        return;
    }
    auto& state = registry.get<RaceStateComponent>(state_entity_);
    state.visual_clock += dt;

    // Permanent tire marks remain on the road for the entire race; only transient FX decay.
    for (auto it = state.fx_particles.begin(); it != state.fx_particles.end();) {
        it->life -= dt;
        if (it->life <= 0.0F) {
            it = state.fx_particles.erase(it);
        } else {
            it->pos += it->vel * dt;
            it->vel = it->vel * std::exp(-2.2F * dt);
            ++it;
        }
    }

    auto view = registry.view<wope::components::TransformComponent,
                              wope::components::SpriteComponent, CarIdentityComponent,
                              CarPhysicsComponent>();
    for (auto entity : view) {
        const auto& tf = view.get<wope::components::TransformComponent>(entity);
        auto& sprite = view.get<wope::components::SpriteComponent>(entity);
        const auto& id = view.get<CarIdentityComponent>(entity);
        const auto& phys = view.get<CarPhysicsComponent>(entity);

        sprite.visible = !(phys.destroyed && phys.explosion_timer < kExplosionDuration * 0.85F);

        const wope::usize ci = static_cast<wope::usize>(id.car_index % kCarCount);
        if (!phys.destroyed) {
            wheel_phase_[ci] = std::fmod(
                wheel_phase_[ci] + std::abs(phys.forward_speed) * dt * 0.24F,
                static_cast<wope::f32>(kCarTireAnimFrames));
        }
        const wope::u32 tire_phase =
            static_cast<wope::u32>(wheel_phase_[ci]) % kCarTireAnimFrames;
        const wope::u32 row = id.livery_index * kCarTireAnimFrames + tire_phase;

        wope::f32 norm_ang = std::fmod(phys.heading, kTwoPi);
        if (norm_ang < 0.0F) {
            norm_ang += kTwoPi;
        }
        const wope::u32 col =
            static_cast<wope::u32>(std::lround(norm_ang / kTwoPi * static_cast<wope::f32>(kCarAngleCount))) %
            kCarAngleCount;
        sprite.source_rect = wope::RectF{
            static_cast<wope::f32>(col * kCarSpriteSize),
            static_cast<wope::f32>(row * kCarSpriteSize),
            static_cast<wope::f32>(kCarSpriteSize),
            static_cast<wope::f32>(kCarSpriteSize),
        };

        const wope::Vec2 pos{tf.position.x, tf.position.y};
        const wope::Vec2 fwd = wope::angle_to_vec2(phys.heading);
        const wope::Vec2 right{-fwd.y, fwd.x};
        const wope::Vec2 rear_l = pos - fwd * 8.0F - right * 3.5F;
        const wope::Vec2 rear_r = pos - fwd * 8.0F + right * 3.5F;

        if (!phys.destroyed) {
            if (phys.drifting && phys.surface == SurfaceType::Asphalt) {
                const bool far_enough = !last_skid_valid_[ci] ||
                                        wope::distance_sq(pos, last_skid_pos_[ci]) >= (2.6F * 2.6F);
                if (far_enough) {
                    const wope::Color skid_col{24U, 26U, 30U, 255U};
                    add_skid(state, rear_l, skid_col, 9999.0F, 2U);
                    add_skid(state, rear_r, skid_col, 9999.0F, 2U);
                    last_skid_pos_[ci] = pos;
                    last_skid_valid_[ci] = true;
                }
            } else if ((phys.surface == SurfaceType::Gravel || phys.surface == SurfaceType::Grass) &&
                       std::abs(phys.forward_speed) > 28.0F) {
                const wope::Color dust_col = phys.surface == SurfaceType::Gravel
                                                 ? wope::Color{206U, 190U, 148U, 255U}
                                                 : wope::Color{96U, 144U, 72U, 255U};
                add_fx(state, rear_l, dust_col, 0.45F, 2U);
                add_fx(state, rear_r, dust_col, 0.45F, 2U);
            }
            if (phys.ers_active) {
                const wope::Color spark =
                    (visual_rng_.next_u32() & 1U) == 0U ? wope::Color{255U, 186U, 42U, 255U}
                                                        : wope::Color{64U, 232U, 255U, 255U};
                add_fx(state, pos - fwd * 10.5F, spark, 0.22F, 2U);
            }

            // Engine damage smoke when low on health (< 45% HP).
            const wope::f32 hp_ratio =
                phys.max_health > 0.0F ? (phys.health / phys.max_health) : 1.0F;
            if (hp_ratio < 0.45F) {
                const bool critical = hp_ratio < 0.25F;
                const wope::u32 roll = visual_rng_.next_u32();
                const bool emit = critical ? ((roll & 1U) == 0U) : ((roll & 3U) == 0U);
                if (emit) {
                    const wope::f32 jx = (visual_rng_.next_unit_f32() - 0.5F) * 4.0F;
                    const wope::f32 jy = (visual_rng_.next_unit_f32() - 0.5F) * 4.0F;
                    const wope::Vec2 spawn = pos + fwd * 2.5F + wope::Vec2{jx, jy};
                    const wope::Vec2 drift =
                        -fwd * (10.0F + visual_rng_.next_unit_f32() * 14.0F) +
                        wope::Vec2{(visual_rng_.next_unit_f32() - 0.5F) * 8.0F,
                                   -14.0F - visual_rng_.next_unit_f32() * 12.0F};
                    wope::Color smoke_col = (roll & 4U) == 0U
                                                ? wope::Color{116U, 120U, 128U, 255U}
                                                : wope::Color{168U, 172U, 178U, 255U};
                    wope::u8 sz = 2U;
                    if (critical) {
                        if ((roll & 12U) == 0U) {
                            smoke_col = wope::Color{255U, 128U, 28U, 255U};
                        } else {
                            smoke_col = (roll & 4U) == 0U
                                            ? wope::Color{44U, 46U, 52U, 255U}
                                            : wope::Color{84U, 88U, 96U, 255U};
                            sz = 3U;
                        }
                    }
                    add_fx(state, spawn, smoke_col, critical ? 0.65F : 0.48F, sz, drift);
                }
            }
        } else {
            // Destroyed car: staged burst sized to coexist inside fx_particles without evicting skids.
            if (phys.explosion_timer > 0.0F) {
                const wope::f32 t =
                    1.0F - std::clamp(phys.explosion_timer / kExplosionDuration, 0.0F, 1.0F);
                const int burst_count = (t < 0.20F) ? 8 : ((t < 0.65F) ? 4 : 2);
                for (int k = 0; k < burst_count; ++k) {
                    const wope::f32 ang = visual_rng_.next_unit_f32() * kTwoPi;
                    const wope::f32 base_spd = (t < 0.20F) ? 55.0F : 26.0F;
                    const wope::f32 spd_span = (t < 0.20F) ? 115.0F : 68.0F;
                    const wope::f32 spd = base_spd + visual_rng_.next_unit_f32() * spd_span;
                    const wope::Vec2 evel{std::cos(ang) * spd,
                                          std::sin(ang) * spd - (t > 0.55F ? 22.0F : 10.0F)};
                    const wope::f32 jitter = (t < 0.25F) ? 4.0F : 10.0F;
                    const wope::Vec2 spawn{pos.x + (visual_rng_.next_unit_f32() - 0.5F) * jitter,
                                           pos.y + (visual_rng_.next_unit_f32() - 0.5F) * jitter};

                    const wope::u32 c_pick = visual_rng_.next_u32() % 6U;
                    wope::Color ecol{255U, 246U, 152U, 255U};
                    wope::u8 sz = 3U;
                    wope::f32 life = 0.36F + visual_rng_.next_unit_f32() * 0.42F;
                    if (t > 0.68F && c_pick >= 2U) {
                        // Billowing dark smoke in final blast stage.
                        ecol = (c_pick & 1U) == 0U ? wope::Color{34U, 36U, 42U, 255U}
                                                   : wope::Color{68U, 66U, 68U, 255U};
                        sz = (c_pick == 5U) ? 5U : 4U;
                        life = 0.72F + visual_rng_.next_unit_f32() * 0.42F;
                    } else if (c_pick == 0U && t < 0.45F) {
                        ecol = {255U, 250U, 196U, 255U};
                        sz = 2U;
                    } else if (c_pick == 1U) {
                        ecol = {255U, 212U, 52U, 255U};
                        sz = 3U;
                    } else if (c_pick == 2U) {
                        ecol = {255U, 118U, 22U, 255U};
                        sz = 4U;
                    } else if (c_pick == 3U) {
                        ecol = {222U, 38U, 22U, 255U};
                        sz = 3U;
                    } else if (c_pick == 4U) {
                        // Flying charred debris chunks.
                        ecol = {28U, 26U, 28U, 255U};
                        sz = 3U;
                        life = 0.62F + visual_rng_.next_unit_f32() * 0.35F;
                    } else {
                        // Thick dark smoke puff.
                        ecol = {58U, 56U, 60U, 255U};
                        sz = 5U;
                        life = 0.68F + visual_rng_.next_unit_f32() * 0.42F;
                    }
                    add_fx(state, spawn, ecol, life, sz, evel);
                }
            } else if ((visual_rng_.next_u32() & 1U) == 0U) {
                const wope::f32 jx = (visual_rng_.next_unit_f32() - 0.5F) * 12.0F;
                const wope::f32 jy = (visual_rng_.next_unit_f32() - 0.5F) * 6.0F;
                const wope::Vec2 drift{(visual_rng_.next_unit_f32() - 0.5F) * 14.0F,
                                       -22.0F - visual_rng_.next_unit_f32() * 18.0F};
                const wope::u32 roll = visual_rng_.next_u32();
                const bool ember = (roll & 7U) == 0U;
                const wope::Color scol = ember
                                             ? ((roll & 8U) == 0U
                                                    ? wope::Color{255U, 152U, 28U, 255U}
                                                    : wope::Color{242U, 74U, 22U, 255U})
                                             : ((roll & 4U) == 0U
                                                    ? wope::Color{32U, 34U, 40U, 255U}
                                                    : wope::Color{62U, 64U, 70U, 255U});
                add_fx(state, {pos.x + jx, pos.y + jy - 2.0F}, scol,
                       ember ? 0.36F : 0.95F, ember ? 2U : 4U, drift);
            }
        }

        if (id.is_player && camera_entity_ != entt::null && registry.valid(camera_entity_) &&
            registry.all_of<wope::components::CameraFollow2DComponent>(camera_entity_)) {
            auto& follow =
                registry.get<wope::components::CameraFollow2DComponent>(camera_entity_);
            follow.target_look_offset = wope::Vec2{
                std::clamp(phys.velocity.x * 0.24F, -38.0F, 38.0F),
                std::clamp(phys.velocity.y * 0.24F, -28.0F, 28.0F),
            };
        }
    }

    // Emit flickering embers & smoke from active lingering fire hazards.
    for (const auto& fire : state.fires) {
        if ((visual_rng_.next_u32() & 3U) == 0U) {
            const wope::f32 ang = visual_rng_.next_unit_f32() * kTwoPi;
            const wope::f32 r = visual_rng_.next_unit_f32() * fire.radius * 0.72F;
            const wope::Vec2 fp{fire.pos.x + std::cos(ang) * r, fire.pos.y + std::sin(ang) * r};
            const bool flame = (visual_rng_.next_u32() & 1U) == 0U;
            const wope::Color fcol =
                flame ? ((visual_rng_.next_u32() & 1U) == 0U
                             ? wope::Color{255U, 156U, 28U, 255U}
                             : wope::Color{242U, 66U, 22U, 255U})
                      : wope::Color{44U, 42U, 46U, 255U};
            const wope::Vec2 vel{(visual_rng_.next_unit_f32() - 0.5F) * 10.0F,
                                 -18.0F - visual_rng_.next_unit_f32() * 14.0F};
            add_fx(state, fp, fcol, flame ? 0.32F : 0.72F, flame ? 2U : 3U, vel);
        }
    }

    // Ambient crossing sky birds & ground birds startled into flight by nearby cars.
    if (state.birds.empty() && track_ != nullptr) {
        seed_ambient_birds(state, track_, visual_rng_);
    }

    std::array<wope::Vec2, kCarCount> car_positions{};
    wope::usize car_pos_count = 0U;
    for (auto entity : view) {
        const auto& tf = view.get<wope::components::TransformComponent>(entity);
        if (car_pos_count < kCarCount) {
            car_positions[car_pos_count++] = {tf.position.x, tf.position.y};
        }
    }

    constexpr wope::f32 kScareDistSq = 56.0F * 56.0F;
    constexpr wope::f32 kBirdMargin = 48.0F;
    for (auto& bird : state.birds) {
        if (bird.state == BirdState::Perched) {
            bird.peck_timer += dt;
            for (wope::usize ci = 0U; ci < car_pos_count; ++ci) {
                const wope::Vec2 away = bird.pos - car_positions[ci];
                const wope::f32 d2 = wope::dot(away, away);
                if (d2 <= kScareDistSq) {
                    const wope::f32 len = std::sqrt(std::max(d2, 0.01F));
                    const wope::Vec2 dir = away / len;
                    const wope::f32 spread = (visual_rng_.next_unit_f32() - 0.5F) * 0.9F;
                    const wope::f32 ca = std::cos(spread);
                    const wope::f32 sa = std::sin(spread);
                    const wope::Vec2 launch_dir{dir.x * ca - dir.y * sa, dir.x * sa + dir.y * ca};
                    const wope::f32 spd = 62.0F + visual_rng_.next_unit_f32() * 30.0F;
                    bird.state = BirdState::Flying;
                    bird.vel = launch_dir * spd;
                    bird.altitude = 1.5F;
                    bird.flap_phase = visual_rng_.next_unit_f32() * kTwoPi;
                    break;
                }
            }
        } else {
            bird.pos += bird.vel * dt;
            const wope::f32 target_alt = bird.crossing ? 14.0F : 11.0F;
            bird.altitude += (target_alt - bird.altitude) * std::min(1.0F, dt * 3.0F);
            bird.flap_phase =
                std::fmod(bird.flap_phase + dt * (bird.crossing ? 9.5F : 15.5F), kTwoPi);

            const bool off_map =
                bird.pos.x < -kBirdMargin ||
                bird.pos.x > static_cast<wope::f32>(kTrackWidth) + kBirdMargin ||
                bird.pos.y < -kBirdMargin ||
                bird.pos.y > static_cast<wope::f32>(kTrackHeight) + kBirdMargin;
            if (off_map) {
                if (bird.crossing) {
                    // Respawn crossing birds from a fresh screen/map edge.
                    const wope::u32 edge = visual_rng_.next_u32() & 3U;
                    const wope::f32 rx = visual_rng_.next_unit_f32() * static_cast<wope::f32>(kTrackWidth);
                    const wope::f32 ry = visual_rng_.next_unit_f32() * static_cast<wope::f32>(kTrackHeight);
                    const wope::f32 spd = 34.0F + visual_rng_.next_unit_f32() * 22.0F;
                    if (edge == 0U) {
                        bird.pos = {-24.0F, ry};
                        bird.vel = {spd, (visual_rng_.next_unit_f32() - 0.5F) * 20.0F};
                    } else if (edge == 1U) {
                        bird.pos = {static_cast<wope::f32>(kTrackWidth) + 24.0F, ry};
                        bird.vel = {-spd, (visual_rng_.next_unit_f32() - 0.5F) * 20.0F};
                    } else if (edge == 2U) {
                        bird.pos = {rx, -24.0F};
                        bird.vel = {(visual_rng_.next_unit_f32() - 0.5F) * 20.0F, spd};
                    } else {
                        bird.pos = {rx, static_cast<wope::f32>(kTrackHeight) + 24.0F};
                        bird.vel = {(visual_rng_.next_unit_f32() - 0.5F) * 20.0F, -spd};
                    }
                } else if (track_ != nullptr && !track_->samples.empty()) {
                    // Re-perch startled ground bird near another track edge for later laps.
                    const SplineSample smp = track_->sample_at_distance(
                        visual_rng_.next_unit_f32() * track_->total_length);
                    const wope::f32 side = (visual_rng_.next_u32() & 1U) == 0U ? 1.0F : -1.0F;
                    const wope::f32 dist =
                        track_->road_half_width + 6.0F + visual_rng_.next_unit_f32() * 24.0F;
                    bird.pos = smp.pos + smp.normal * (side * dist);
                    bird.vel = {0.0F, 0.0F};
                    bird.altitude = 0.0F;
                    bird.peck_timer = visual_rng_.next_unit_f32() * 2.0F;
                    bird.state = BirdState::Perched;
                }
            }
        }
    }
}

TrackOverlayRenderSystem::TrackOverlayRenderSystem(wope::Renderer& renderer,
                                                   wope::Vec2 viewport_size,
                                                   const TrackData* track,
                                                   entt::entity state_entity)
    : renderer_(renderer),
      viewport_size_(viewport_size),
      track_(track),
      state_entity_(state_entity) {}

void TrackOverlayRenderSystem::render_ground(entt::registry& registry) {
    if (track_ == nullptr || state_entity_ == entt::null || !registry.valid(state_entity_)) {
        return;
    }

    const auto& state = registry.get<RaceStateComponent>(state_entity_);
    const auto cam = wope::components::resolve_primary_camera(registry);
    const auto frame =
        wope::components::compute_world_canvas_frame(cam.position, viewport_size_, cam.zoom);

    // Animated world map tiles (swaying grass blades / flowers & shimmering harbor water).
    if (!track_->samples.empty()) {
        constexpr wope::i32 kTile = 16;
        const wope::i32 min_tx =
            std::max(0, static_cast<wope::i32>(std::floor((frame.world_origin.x - 16.0F) / 16.0F)));
        const wope::i32 max_tx = std::min(
            static_cast<wope::i32>(kTrackWidth / 16U) - 1,
            static_cast<wope::i32>(
                std::ceil((frame.world_origin.x + frame.canvas_src.w + 16.0F) / 16.0F)));
        const wope::i32 min_ty =
            std::max(0, static_cast<wope::i32>(std::floor((frame.world_origin.y - 16.0F) / 16.0F)));
        const wope::i32 max_ty = std::min(
            static_cast<wope::i32>(kTrackHeight / 16U) - 1,
            static_cast<wope::i32>(
                std::ceil((frame.world_origin.y + frame.canvas_src.h + 16.0F) / 16.0F)));

        const auto& pal = track_->palette;
        const wope::Color blade_hi{
            static_cast<wope::u8>(std::min(255, static_cast<int>(pal.turf_a.r) + 28)),
            static_cast<wope::u8>(std::min(255, static_cast<int>(pal.turf_a.g) + 34)),
            static_cast<wope::u8>(std::min(255, static_cast<int>(pal.turf_a.b) + 18)), 255U};
        const wope::Color blade_lo{
            static_cast<wope::u8>(std::max(0, static_cast<int>(pal.turf_b.r) - 18)),
            static_cast<wope::u8>(std::max(0, static_cast<int>(pal.turf_b.g) - 18)),
            static_cast<wope::u8>(std::max(0, static_cast<int>(pal.turf_b.b) - 14)), 255U};
        const wope::Color water_glint{188U, 232U, 248U, 255U};

        for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
            for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
                const wope::u32 h =
                    anim_tile_hash(static_cast<wope::u32>(tx), static_cast<wope::u32>(ty));
                const wope::f32 wx = static_cast<wope::f32>(tx * kTile) + 8.0F;
                const wope::f32 wy = static_cast<wope::f32>(ty * kTile) + 8.0F;
                const TrackQueryResult q = track_->sample_at({wx, wy});
                if (q.surface != SurfaceType::Grass ||
                    std::abs(q.signed_offset) <= track_->corridor_half_width + 9.0F) {
                    continue;
                }

                if (pal.has_water_backdrop) {
                    // Animated shimmering harbor waves outside the Monaco seawall.
                    if (std::abs(q.signed_offset) > track_->corridor_half_width + 30.0F &&
                        (h & 3U) == 0U) {
                        const wope::f32 drift = std::fmod(
                            state.visual_clock * 14.0F + static_cast<wope::f32>(h & 15U), 12.0F);
                        const wope::f32 pulse = std::sin(
                            state.visual_clock * 3.2F + static_cast<wope::f32>(tx + ty) * 0.7F);
                        if (pulse > 0.25F) {
                            const wope::Vec2 cp = wope::components::snap_to_canvas_grid(
                                {static_cast<wope::f32>(tx * kTile) + 2.0F + drift * 0.65F, wy},
                                frame.world_origin);
                            const wope::f32 len = pulse > 0.65F ? 5.0F : 3.0F;
                            renderer_.draw_rect_filled({cp.x, cp.y, len, 1.0F}, water_glint);
                        }
                    }
                    continue;
                }

                // Wind-swaying grass blade tufts & wildflowers on turf circuits.
                if ((h % 3U) != 0U) {
                    continue;
                }
                const wope::f32 ox = static_cast<wope::f32>((h >> 4U) % 9U) + 3.0F;
                const wope::f32 oy = static_cast<wope::f32>((h >> 8U) % 7U) + 5.0F;
                const wope::Vec2 base = wope::components::snap_to_canvas_grid(
                    {static_cast<wope::f32>(tx * kTile) + ox,
                     static_cast<wope::f32>(ty * kTile) + oy},
                    frame.world_origin);

                const wope::f32 wave = std::sin(state.visual_clock * 3.0F +
                                                static_cast<wope::f32>(tx) * 0.48F +
                                                static_cast<wope::f32>(ty) * 0.26F);
                const wope::f32 sway = wave > 0.35F ? 1.0F : (wave < -0.35F ? -1.0F : 0.0F);

                // Root shadow pixel + 2 swaying blades.
                renderer_.draw_rect_filled({base.x - 1.0F, base.y, 4.0F, 1.0F}, blade_lo);
                renderer_.draw_point({base.x, base.y - 1.0F}, blade_hi);
                renderer_.draw_point({base.x + sway, base.y - 2.0F}, blade_hi);
                renderer_.draw_point({base.x + 2.0F, base.y - 1.0F}, blade_hi);
                renderer_.draw_point({base.x + 2.0F + sway, base.y - 2.0F}, blade_hi);
                if ((h & 15U) == 0U) {
                    // Occasional tiny wildflower speck bobbing with the wind.
                    const wope::Color petal = (h & 16U) == 0U ? wope::Color{246U, 232U, 96U, 255U}
                                                              : wope::Color{246U, 248U, 250U, 255U};
                    renderer_.draw_point({base.x + 1.0F + sway, base.y - 3.0F}, petal);
                }
            }
        }
    }

    // Permanent tire marks culled strictly to the visible world canvas.
    constexpr wope::f32 kCw = static_cast<wope::f32>(kWorldCanvasWidth);
    constexpr wope::f32 kCh = static_cast<wope::f32>(kWorldCanvasHeight);
    for (const auto& s : state.skids) {
        const wope::Vec2 cp = wope::components::snap_to_canvas_grid(s.pos, frame.world_origin);
        const wope::f32 sz = static_cast<wope::f32>(s.size);
        if (cp.x + sz < 0.0F || cp.y + sz < 0.0F || cp.x > kCw || cp.y > kCh) {
            continue;
        }
        renderer_.draw_rect_filled(wope::RectF{cp.x, cp.y, sz, sz}, s.color);
    }

    // Destructible trackside props (intact sprites or scattered broken rubble) beneath cars.
    for (wope::usize pi = 0U; pi < track_->destructibles.size(); ++pi) {
        const auto& prop = track_->destructibles[pi];
        const bool broken = (pi < state.destructibles_broken.size() &&
                             state.destructibles_broken[pi] != 0U);
        const wope::Vec2 cp = wope::components::snap_to_canvas_grid(prop.pos, frame.world_origin);
        if (cp.x < -16.0F || cp.y < -16.0F || cp.x > kCw + 16.0F || cp.y > kCh + 16.0F) {
            continue;
        }
        if (broken) {
            if (prop.kind == 0U) {
                renderer_.draw_rect_filled({cp.x - 3.0F, cp.y, 2.0F, 2.0F}, {255U, 128U, 24U, 255U});
                renderer_.draw_rect_filled({cp.x + 1.0F, cp.y - 2.0F, 2.0F, 1.0F}, {242U, 244U, 246U, 255U});
                renderer_.draw_point({cp.x, cp.y + 2.0F}, {28U, 28U, 32U, 255U});
            } else if (prop.kind == 1U) {
                renderer_.draw_rect_filled({cp.x - 3.0F, cp.y - 1.0F, 3.0F, 2.0F}, {224U, 46U, 38U, 255U});
                renderer_.draw_rect_filled({cp.x + 1.0F, cp.y + 1.0F, 3.0F, 1.0F}, {242U, 244U, 246U, 255U});
            } else if (prop.kind == 2U) {
                renderer_.draw_rect_filled({cp.x - 4.0F, cp.y - 1.0F, 4.0F, 2.0F}, {132U, 90U, 48U, 255U});
                renderer_.draw_rect_filled({cp.x + 1.0F, cp.y + 1.0F, 3.0F, 2.0F}, {168U, 118U, 64U, 255U});
                renderer_.draw_point({cp.x - 1.0F, cp.y + 3.0F}, {92U, 60U, 32U, 255U});
            } else {
                renderer_.draw_point({cp.x - 3.0F, cp.y - 1.0F}, {246U, 224U, 68U, 255U});
                renderer_.draw_point({cp.x + 2.0F, cp.y - 2.0F}, {236U, 98U, 146U, 255U});
                renderer_.draw_point({cp.x, cp.y + 2.0F}, {84U, 148U, 64U, 255U});
                renderer_.draw_point({cp.x + 3.0F, cp.y + 1.0F}, {248U, 248U, 250U, 255U});
            }
            continue;
        }
        if (prop.kind == 0U) {
            renderer_.draw_rect_filled({cp.x - 2.0F, cp.y - 1.0F, 5.0F, 4.0F}, {30U, 30U, 34U, 255U});
            renderer_.draw_rect_filled({cp.x - 1.0F, cp.y - 2.0F, 3.0F, 4.0F}, {255U, 122U, 22U, 255U});
            renderer_.draw_rect_filled({cp.x - 1.0F, cp.y - 1.0F, 3.0F, 1.0F}, {246U, 248U, 250U, 255U});
            renderer_.draw_point({cp.x, cp.y - 3.0F}, {255U, 138U, 28U, 255U});
        } else if (prop.kind == 1U) {
            renderer_.draw_rect_filled({cp.x - 2.0F, cp.y - 3.0F, 5.0F, 6.0F}, {24U, 26U, 30U, 255U});
            renderer_.draw_rect_filled({cp.x - 1.0F, cp.y - 3.0F, 3.0F, 5.0F}, {226U, 42U, 34U, 255U});
            renderer_.draw_rect_filled({cp.x - 1.0F, cp.y - 1.0F, 3.0F, 2.0F}, {246U, 248U, 250U, 255U});
        } else if (prop.kind == 2U) {
            renderer_.draw_rect_filled({cp.x - 4.0F, cp.y - 3.0F, 9.0F, 8.0F}, {36U, 26U, 18U, 255U});
            renderer_.draw_rect_filled({cp.x - 3.0F, cp.y - 2.0F, 7.0F, 6.0F}, {168U, 118U, 64U, 255U});
            renderer_.draw_line({cp.x - 3.0F, cp.y - 2.0F}, {cp.x + 3.0F, cp.y + 3.0F}, {112U, 74U, 36U, 255U});
            renderer_.draw_line({cp.x - 3.0F, cp.y + 3.0F}, {cp.x + 3.0F, cp.y - 2.0F}, {112U, 74U, 36U, 255U});
        } else {
            renderer_.draw_rect_filled({cp.x - 4.0F, cp.y - 3.0F, 8.0F, 6.0F}, {52U, 128U, 48U, 255U});
            renderer_.draw_point({cp.x - 2.0F, cp.y - 1.0F}, {246U, 224U, 68U, 255U});
            renderer_.draw_point({cp.x + 1.0F, cp.y - 2.0F}, {236U, 98U, 146U, 255U});
            renderer_.draw_point({cp.x + 2.0F, cp.y + 1.0F}, {248U, 248U, 250U, 255U});
            renderer_.draw_point({cp.x - 1.0F, cp.y + 1.0F}, {246U, 224U, 68U, 255U});
        }
    }

    // Perched ground birds on grass/runoff beneath cars.
    for (const auto& bird : state.birds) {
        if (bird.state != BirdState::Perched) {
            continue;
        }
        const wope::Vec2 ground = wope::components::snap_to_canvas_grid(bird.pos, frame.world_origin);
        if (ground.x < -12.0F || ground.y < -12.0F || ground.x > kCw + 12.0F || ground.y > kCh + 12.0F) {
            continue;
        }
        wope::Color body{236U, 240U, 244U, 255U};
        if (bird.tint == 1U) {
            body = {38U, 42U, 50U, 255U};
        } else if (bird.tint == 2U) {
            body = {152U, 108U, 72U, 255U};
        }
        const bool peck = std::fmod(bird.peck_timer, 3.0F) < 0.22F;
        renderer_.draw_rect_filled({ground.x - 1.0F, ground.y + 1.0F, 3.0F, 1.0F},
                                   {24U, 28U, 24U, 255U});
        renderer_.draw_rect_filled({ground.x - 1.0F, ground.y - 1.0F, 2.0F, 2.0F}, body);
        renderer_.draw_point({ground.x + 1.0F, peck ? ground.y : ground.y - 1.0F},
                             {242U, 192U, 52U, 255U});
    }

    // Wide charred scorch craters for destroyed cars (beneath active cars & fireballs).
    auto crater_view = registry.view<wope::components::TransformComponent, CarPhysicsComponent>();
    for (auto entity : crater_view) {
        const auto& phys = crater_view.get<CarPhysicsComponent>(entity);
        if (!phys.destroyed) {
            continue;
        }
        const auto& tf = crater_view.get<wope::components::TransformComponent>(entity);
        const wope::Vec2 cp =
            wope::components::snap_to_canvas_grid({tf.position.x, tf.position.y}, frame.world_origin);
        draw_filled_circle(renderer_, cp, 15, {38U, 34U, 32U, 255U});
        draw_filled_circle(renderer_, cp, 10, {20U, 18U, 18U, 255U});
        renderer_.draw_rect_filled({cp.x - 7.0F, cp.y - 3.0F, 14.0F, 6.0F}, {54U, 48U, 46U, 255U});
        renderer_.draw_rect_filled({cp.x - 5.0F, cp.y - 5.0F, 3.0F, 2.0F}, {28U, 26U, 28U, 255U});
        renderer_.draw_rect_filled({cp.x + 3.0F, cp.y + 3.0F, 4.0F, 2.0F}, {32U, 28U, 28U, 255U});
        const bool ember_blink = (static_cast<wope::i32>(state.visual_clock * 10.0F) & 1) == 0;
        renderer_.draw_point({cp.x - 2.0F, cp.y - 1.0F},
                             ember_blink ? wope::Color{255U, 146U, 28U, 255U}
                                         : wope::Color{216U, 56U, 22U, 255U});
        renderer_.draw_point({cp.x + 2.0F, cp.y + 1.0F},
                             ember_blink ? wope::Color{216U, 56U, 22U, 255U}
                                         : wope::Color{255U, 186U, 44U, 255U});
    }
}

void TrackOverlayRenderSystem::update(entt::registry& registry, [[maybe_unused]] wope::f32 dt) {
    if (track_ == nullptr || state_entity_ == entt::null || !registry.valid(state_entity_)) {
        return;
    }

    const auto& state = registry.get<RaceStateComponent>(state_entity_);
    const auto cam = wope::components::resolve_primary_camera(registry);
    const auto frame =
        wope::components::compute_world_canvas_frame(cam.position, viewport_size_, cam.zoom);
    constexpr wope::f32 kCw = static_cast<wope::f32>(kWorldCanvasWidth);
    constexpr wope::f32 kCh = static_cast<wope::f32>(kWorldCanvasHeight);

    // Lingering burning fire hazards left behind by explosions.
    for (wope::usize fi = 0U; fi < state.fires.size(); ++fi) {
        const auto& fire = state.fires[fi];
        const wope::Vec2 cp = wope::components::snap_to_canvas_grid(fire.pos, frame.world_origin);
        if (cp.x < -24.0F || cp.y < -24.0F || cp.x > kCw + 24.0F || cp.y > kCh + 24.0F) {
            continue;
        }
        const wope::f32 fade = std::clamp(fire.life / 2.2F, 0.25F, 1.0F);
        const wope::i32 base_r = std::max(3, static_cast<wope::i32>(fire.radius * fade));
        const wope::f32 flick = std::sin(state.visual_clock * 16.0F + static_cast<wope::f32>(fi) * 2.1F);
        const wope::f32 flick2 = std::cos(state.visual_clock * 21.0F + static_cast<wope::f32>(fi) * 3.3F);

        draw_filled_circle(renderer_, cp, base_r, {34U, 26U, 24U, 255U});
        draw_filled_circle(renderer_, {cp.x, cp.y - 1.0F}, std::max(2, base_r - 2),
                           {218U, 42U, 20U, 255U});
        draw_filled_circle(renderer_, {cp.x + std::round(flick), cp.y - 2.0F},
                           std::max(1, static_cast<wope::i32>(base_r * 0.65F)),
                           {255U, 128U, 22U, 255U});
        if (fade > 0.35F) {
            draw_filled_circle(renderer_, {cp.x + std::round(flick2), cp.y - 3.0F},
                               std::max(1, static_cast<wope::i32>(base_r * 0.38F)),
                               {255U, 232U, 88U, 255U});
        }
    }

    // Transient dust, sparks, smoke, and explosion debris (viewport-culled).
    for (const auto& s : state.fx_particles) {
        const wope::Vec2 cp = wope::components::snap_to_canvas_grid(s.pos, frame.world_origin);
        const wope::f32 sz = static_cast<wope::f32>(s.size);
        if (cp.x + sz < 0.0F || cp.y + sz < 0.0F || cp.x > kCw || cp.y > kCh) {
            continue;
        }
        renderer_.draw_rect_filled(wope::RectF{cp.x, cp.y, sz, sz}, s.color);
    }

    // Overhead start/finish gantry arch so cars visibly pass beneath it.
    if (!track_->samples.empty()) {
        const SplineSample s0 = track_->sample_at_distance(0.0F);
        const wope::f32 half = track_->road_half_width + 7.0F;
        const wope::Vec2 p_l = s0.pos - s0.normal * half;
        const wope::Vec2 p_r = s0.pos + s0.normal * half;
        const wope::Vec2 cl = wope::components::snap_to_canvas_grid(p_l, frame.world_origin);
        const wope::Vec2 cr = wope::components::snap_to_canvas_grid(p_r, frame.world_origin);
        renderer_.draw_line(cl, cr, {36U, 40U, 48U, 255U});
        renderer_.draw_line({cl.x, cl.y - 1.0F}, {cr.x, cr.y - 1.0F}, {225U, 28U, 32U, 255U});
        renderer_.draw_line({cl.x, cl.y + 1.0F}, {cr.x, cr.y + 1.0F}, {238U, 240U, 244U, 255U});
        // Support pillars.
        renderer_.draw_rect_filled({cl.x - 2.0F, cl.y - 2.0F, 5.0F, 5.0F}, {22U, 24U, 30U, 255U});
        renderer_.draw_rect_filled({cr.x - 2.0F, cr.y - 2.0F, 5.0F, 5.0F}, {22U, 24U, 30U, 255U});
    }

    // Crisp player indicator chevron, remote P# tag, and expanding explosion fireballs.
    const auto& roster = get_driver_roster();
    auto car_view = registry.view<wope::components::TransformComponent, CarIdentityComponent,
                                  CarPhysicsComponent>();
    for (auto entity : car_view) {
        const auto& tf = car_view.get<wope::components::TransformComponent>(entity);
        const auto& id = car_view.get<CarIdentityComponent>(entity);
        const auto& phys = car_view.get<CarPhysicsComponent>(entity);
        const wope::Vec2 cp =
            wope::components::snap_to_canvas_grid({tf.position.x, tf.position.y}, frame.world_origin);

        if (phys.destroyed) {
            if (phys.explosion_timer > 0.0F) {
                const wope::f32 t =
                    1.0F - std::clamp(phys.explosion_timer / kExplosionDuration, 0.0F, 1.0F);
                const wope::f32 ease_out = 1.0F - (1.0F - t) * (1.0F - t);

                // 1) Twin expanding shockwave rings.
                if (t < 0.62F) {
                    const wope::f32 st = t / 0.62F;
                    const wope::i32 shock_r = static_cast<wope::i32>(6.0F + st * 50.0F);
                    const wope::Color shock_col =
                        st < 0.35F ? wope::Color{255U, 250U, 210U, 255U}
                                   : wope::Color{255U, 168U, 56U, 255U};
                    renderer_.draw_circle_outline(cp, shock_r, shock_col);
                    renderer_.draw_circle_outline(cp, shock_r + 1, shock_col);
                }
                if (t > 0.08F && t < 0.78F) {
                    const wope::f32 st2 = (t - 0.08F) / 0.70F;
                    const wope::i32 shock_r2 = static_cast<wope::i32>(5.0F + st2 * 38.0F);
                    renderer_.draw_circle_outline(cp, shock_r2, {226U, 58U, 24U, 255U});
                }

                // 2) Sharp radial blast speed-lines during initial detonation.
                if (t < 0.24F) {
                    const wope::f32 rt = t / 0.24F;
                    const wope::f32 r_in = 8.0F + rt * 18.0F;
                    const wope::f32 r_out = r_in + 12.0F + (1.0F - rt) * 14.0F;
                    const wope::Color ray_col =
                        rt < 0.5F ? wope::Color{255U, 252U, 216U, 255U}
                                  : wope::Color{255U, 196U, 64U, 255U};
                    for (int ri = 0; ri < 12; ++ri) {
                        const wope::f32 ang =
                            static_cast<wope::f32>(ri) * (kTwoPi / 12.0F) + 0.17F;
                        const wope::Vec2 dir{std::cos(ang), std::sin(ang)};
                        renderer_.draw_line(cp + dir * r_in, cp + dir * r_out, ray_col);
                    }
                }

                // 3) Massive multi-lobe billowing fireball.
                if (t < 0.80F) {
                    const wope::f32 ft = t / 0.80F;
                    const wope::f32 swell =
                        ft < 0.35F ? (0.45F + (ft / 0.35F) * 0.55F)
                                   : std::max(0.0F, 1.0F - ((ft - 0.35F) / 0.65F) * 0.72F);
                    const wope::i32 main_r = std::max(2, static_cast<wope::i32>(26.0F * swell));
                    const wope::f32 lobe_spread = 7.0F + ease_out * 14.0F;
                    const wope::f32 spin = t * 1.4F;
                    const std::array<wope::f32, 6> lobe_angles = {
                        0.0F, 1.05F, 2.09F, 3.14F, 4.19F, 5.24F};
                    const std::array<wope::f32, 6> lobe_scales = {
                        0.68F, 0.58F, 0.72F, 0.62F, 0.70F, 0.56F};

                    // Dark smoke outer rim on late fireball.
                    if (ft > 0.38F) {
                        draw_filled_circle(renderer_, cp, main_r + 4, {46U, 42U, 44U, 255U});
                        for (wope::usize li = 0U; li < lobe_angles.size(); ++li) {
                            const wope::Vec2 off{
                                std::cos(lobe_angles[li] + spin) * lobe_spread,
                                std::sin(lobe_angles[li] + spin) * lobe_spread * 0.88F};
                            const wope::i32 lr = std::max(
                                2, static_cast<wope::i32>(static_cast<wope::f32>(main_r) *
                                                          lobe_scales[li]) + 3);
                            draw_filled_circle(renderer_, cp + off, lr, {46U, 42U, 44U, 255U});
                        }
                    }

                    // Deep crimson outer blast lobes.
                    draw_filled_circle(renderer_, cp, main_r, {212U, 38U, 20U, 255U});
                    for (wope::usize li = 0U; li < lobe_angles.size(); ++li) {
                        const wope::Vec2 off{
                            std::cos(lobe_angles[li] + spin) * lobe_spread,
                            std::sin(lobe_angles[li] + spin) * lobe_spread * 0.88F};
                        const wope::i32 lr = std::max(
                            2, static_cast<wope::i32>(static_cast<wope::f32>(main_r) *
                                                      lobe_scales[li]));
                        draw_filled_circle(renderer_, cp + off, lr, {212U, 38U, 20U, 255U});
                    }

                    // Blazing orange mid body.
                    const wope::i32 orange_r = std::max(2, static_cast<wope::i32>(main_r * 0.78F));
                    draw_filled_circle(renderer_, cp, orange_r, {255U, 122U, 22U, 255U});
                    for (wope::usize li = 0U; li < lobe_angles.size(); ++li) {
                        const wope::Vec2 off{
                            std::cos(lobe_angles[li] + spin) * (lobe_spread * 0.82F),
                            std::sin(lobe_angles[li] + spin) * (lobe_spread * 0.74F)};
                        const wope::i32 lr = std::max(
                            1, static_cast<wope::i32>(static_cast<wope::f32>(orange_r) *
                                                      lobe_scales[li]));
                        draw_filled_circle(renderer_, cp + off, lr, {255U, 122U, 22U, 255U});
                    }

                    // Hot yellow inner flame.
                    if (ft < 0.78F) {
                        const wope::i32 yellow_r =
                            std::max(1, static_cast<wope::i32>(main_r * 0.56F));
                        draw_filled_circle(renderer_, cp, yellow_r, {255U, 224U, 64U, 255U});
                    }

                    // Blinding white-hot flash core during initial detonation.
                    if (t < 0.28F) {
                        const wope::f32 wt = 1.0F - (t / 0.28F);
                        const wope::i32 white_r =
                            std::max(3, static_cast<wope::i32>(16.0F * wt + 4.0F));
                        draw_filled_circle(renderer_, cp, white_r, {255U, 252U, 214U, 255U});
                    }
                }

                // 4) Staggered secondary popping fuel-tank blasts around the wreck.
                struct SubBlast {
                    wope::f32 start_t;
                    wope::f32 end_t;
                    wope::Vec2 offset;
                    wope::f32 max_r;
                };
                const std::array<SubBlast, 3> subs = {{
                    {0.22F, 0.52F, {-14.0F, -9.0F}, 13.0F},
                    {0.40F, 0.72F, {15.0F, -7.0F}, 14.0F},
                    {0.58F, 0.90F, {-4.0F, 12.0F}, 11.0F},
                }};
                for (const auto& sb : subs) {
                    if (t < sb.start_t || t > sb.end_t) {
                        continue;
                    }
                    const wope::f32 st = (t - sb.start_t) / (sb.end_t - sb.start_t);
                    const wope::f32 env = std::sin(st * kPi);
                    const wope::Vec2 sc = cp + sb.offset;
                    const wope::i32 sr = std::max(2, static_cast<wope::i32>(sb.max_r * env));
                    draw_filled_circle(renderer_, sc, sr, {226U, 46U, 20U, 255U});
                    draw_filled_circle(renderer_, sc, std::max(1, sr - 2),
                                       {255U, 138U, 24U, 255U});
                    if (st < 0.55F) {
                        draw_filled_circle(renderer_, sc, std::max(1, sr - 4),
                                           {255U, 246U, 152U, 255U});
                    }
                    renderer_.draw_circle_outline(
                        sc, static_cast<wope::i32>(sr + 3 + st * 8.0F),
                        {255U, 206U, 72U, 255U});
                }
            }
        }

        if (id.is_player) {
            const wope::Color marker =
                phys.destroyed ? wope::Color{240U, 64U, 52U, 255U}
                               : wope::Color{250U, 214U, 48U, 255U};
            renderer_.draw_rect_filled({cp.x - 1.0F, cp.y - 13.0F, 3.0F, 2.0F}, marker);
            renderer_.draw_point({cp.x, cp.y - 11.0F}, marker);
            renderer_.draw_point({cp.x, cp.y - 14.0F}, {18U, 20U, 24U, 255U});
        } else if (id.is_human) {
            char tag[8]{};
            std::snprintf(tag, sizeof(tag), "P%u", id.car_index + 1U);
            renderer_.draw_rect_filled({cp.x - 5.0F, cp.y - 17.0F, 10.0F, 7.0F},
                                       {14U, 18U, 24U, 255U});
            wope::draw_pixel_text(renderer_, {cp.x - 3.0F, cp.y - 16.0F}, tag,
                                  {72U, 224U, 248U, 255U}, 1);
        } else if (state.show_debug) {
            wope::draw_pixel_text(renderer_, {cp.x - 5.0F, cp.y - 16.0F}, roster[id.car_index].code,
                                  {242U, 244U, 248U, 255U}, 1);
        }

        if (state.show_debug) {
            renderer_.draw_circle_outline(cp, static_cast<wope::i32>(phys.collision_radius),
                                          {64U, 255U, 128U, 255U});
            if (const auto* ai = registry.try_get<AIControllerComponent>(entity);
                ai != nullptr && (!(id.is_human || id.is_player) || ai->autopilot_enabled)) {
                const wope::Vec2 lt =
                    wope::components::snap_to_canvas_grid(ai->lookahead_target, frame.world_origin);
                renderer_.draw_line(cp, lt, {255U, 224U, 64U, 255U});
                renderer_.draw_rect_filled({lt.x - 1.0F, lt.y - 1.0F, 3.0F, 3.0F},
                                           {255U, 80U, 80U, 255U});
            }
        }
    }

    // Small ambient birds: winged birds soaring overhead (perched birds draw in render_ground).
    for (const auto& bird : state.birds) {
        if (bird.state != BirdState::Flying) {
            continue;
        }
        const wope::Vec2 ground = wope::components::snap_to_canvas_grid(bird.pos, frame.world_origin);
        if (ground.x < -24.0F || ground.y < -24.0F ||
            ground.x > static_cast<wope::f32>(kWorldCanvasWidth) + 24.0F ||
            ground.y > static_cast<wope::f32>(kWorldCanvasHeight) + 24.0F) {
            continue;
        }
        wope::Color body{236U, 240U, 244U, 255U};
        wope::Color wing{176U, 186U, 198U, 255U};
        if (bird.tint == 1U) {
            body = {38U, 42U, 50U, 255U};
            wing = {68U, 74U, 86U, 255U};
        } else if (bird.tint == 2U) {
            body = {152U, 108U, 72U, 255U};
            wing = {112U, 76U, 48U, 255U};
        }

        const wope::Vec2 bp = wope::components::snap_to_canvas_grid(
            {bird.pos.x, bird.pos.y - bird.altitude}, frame.world_origin);
        const wope::Vec2 sh = wope::components::snap_to_canvas_grid(
            {bird.pos.x + bird.altitude * 0.45F, bird.pos.y + bird.altitude * 0.40F},
            frame.world_origin);
        renderer_.draw_rect_filled({sh.x - 1.0F, sh.y, 2.0F, 1.0F}, {20U, 24U, 22U, 255U});

        const wope::f32 wsin = std::sin(bird.flap_phase);
        const wope::f32 wy = (wsin > 0.35F) ? -1.0F : ((wsin < -0.35F) ? 1.0F : 0.0F);
        renderer_.draw_point(bp, body);
        renderer_.draw_point({bp.x - 1.0F, bp.y + wy}, wing);
        renderer_.draw_point({bp.x - 2.0F, bp.y + wy}, wing);
        renderer_.draw_point({bp.x + 1.0F, bp.y + wy}, wing);
        renderer_.draw_point({bp.x + 2.0F, bp.y + wy}, wing);
    }

    if (state.show_debug) {
        const wope::usize n = track_->samples.size();
        for (wope::usize i = 0U; i < n; i += 2U) {
            const wope::Vec2 a =
                wope::components::snap_to_canvas_grid(track_->samples[i].pos, frame.world_origin);
            const wope::Vec2 b = wope::components::snap_to_canvas_grid(
                track_->samples[(i + 2U) % n].pos, frame.world_origin);
            renderer_.draw_line(a, b, {255U, 255U, 255U, 255U});
        }
    }
}

}  // namespace f1_racer
