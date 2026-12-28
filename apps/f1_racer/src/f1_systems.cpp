#include "f1_systems.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <entt/entity/registry.hpp>
#include <span>
#include <string>
#include <vector>

#include "f1_art.hpp"
#include "wope/core/events.hpp"
#include "wope/core/log.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/sprite.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/ecs/registry_utils.hpp"
#include "wope/platform/input.hpp"
#include "wope/renderer/bitmap_font.hpp"
#include "wope/renderer/effects.hpp"
#include "wope/renderer/renderer.hpp"
#include "wope/renderer/weather_fx.hpp"

namespace f1_racer {

namespace {

struct SurfaceParams {
    wope::f32 max_speed{185.0F};
    wope::f32 accel{175.0F};
    wope::f32 lateral_grip{12.5F};
    wope::f32 drag{0.25F};
    wope::f32 brake_decel{250.0F};
};

/// Returns true when two cars occupy the same elevation layer OR straddle the same ramp seam
/// (adjacent along the spline) rather than sitting on separate decks of an over/under crossing.
[[nodiscard]] bool cars_on_same_road_span(wope::u8 layer_a, wope::f32 s_a, wope::u8 layer_b,
                                          wope::f32 s_b, wope::f32 total_length,
                                          wope::f32 max_seam_s_dist) noexcept {
    if (layer_a == layer_b) {
        return true;
    }
    if (total_length <= 0.0F) {
        return false;
    }
    return wope::wrapped_distance(s_a, s_b, total_length) <= max_seam_s_dist;
}

[[nodiscard]] constexpr SurfaceParams get_surface_params(SurfaceType surface) noexcept {
    switch (surface) {
        case SurfaceType::Asphalt:
            return SurfaceParams{185.0F, 175.0F, 22.0F, 0.25F, 250.0F};
        case SurfaceType::Kerb:
            return SurfaceParams{172.0F, 162.0F, 15.0F, 0.35F, 225.0F};
        case SurfaceType::Gravel:
            return SurfaceParams{92.0F, 98.0F, 5.5F, 1.90F, 210.0F};
        case SurfaceType::Grass:
        case SurfaceType::Barrier:
            return SurfaceParams{112.0F, 115.0F, 6.2F, 1.20F, 215.0F};
        case SurfaceType::Ice:
            return SurfaceParams{180.0F, 136.0F, 2.60F, 0.14F, 150.0F};
    }
    return SurfaceParams{};
}

[[nodiscard]] WeatherType resolve_race_weather(const entt::registry& registry) {
    const auto* state = wope::ecs::find_singleton<RaceStateComponent>(registry);
    return (state != nullptr) ? state->weather : WeatherType::Sunshine;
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

void add_skid(RaceStateComponent& state, wope::Vec2 pos, wope::Color color, wope::f32 life,
              wope::u8 size, wope::u8 layer = kTrackLayerGround) {
    state.skids.emit(layer,
                     wope::fx::Particle{.pos = pos, .color = color, .life = life, .size = size});
}

void add_fx(RaceStateComponent& state, wope::Vec2 pos, wope::Color color, wope::f32 life,
            wope::u8 size, wope::Vec2 vel = {0.0F, 0.0F}, wope::u8 layer = kTrackLayerGround) {
    state.fx_particles.emit(
        layer,
        wope::fx::Particle{.pos = pos, .vel = vel, .color = color, .life = life, .size = size});
}

void spawn_prop_debris(RaceStateComponent& state, const DestructiblePropDef& prop,
                       wope::Vec2 car_vel, TrackTheme theme) {
    wope::Color c0{255U, 128U, 24U, 255U};
    wope::Color c1{244U, 246U, 248U, 255U};
    wope::u32 debris_count = 9U;
    int smoke_count = 0;
    wope::Color smoke_a{132U, 136U, 144U, 255U};
    wope::Color smoke_b{196U, 200U, 208U, 255U};

    if (prop.kind == kDestructibleBollard) {
        c0 = {224U, 46U, 38U, 255U};
        c1 = {244U, 246U, 248U, 255U};
    } else if (prop.kind == kDestructibleCrate) {
        c0 = {168U, 118U, 64U, 255U};
        c1 = {122U, 82U, 42U, 255U};
        debris_count = 11U;
        smoke_count = 5;
        smoke_a = {162U, 144U, 122U, 255U};
        smoke_b = {206U, 196U, 182U, 255U};
    } else if (prop.kind == kDestructibleThemeCluster) {
        smoke_count = 3;
        switch (theme) {
            case TrackTheme::Arctic:
                c0 = {236U, 248U, 255U, 255U};
                c1 = {158U, 210U, 244U, 255U};
                smoke_a = {216U, 238U, 252U, 255U};
                smoke_b = {244U, 250U, 255U, 255U};
                break;
            case TrackTheme::Volcano:
                c0 = {255U, 138U, 34U, 255U};
                c1 = {78U, 54U, 52U, 255U};
                smoke_a = {76U, 68U, 72U, 255U};
                smoke_b = {242U, 128U, 44U, 255U};
                break;
            case TrackTheme::Galaxy:
                c0 = {216U, 96U, 255U, 255U};
                c1 = {68U, 232U, 255U, 255U};
                smoke_a = {174U, 94U, 244U, 255U};
                smoke_b = {92U, 224U, 252U, 255U};
                break;
            case TrackTheme::Clouds:
                c0 = {254U, 252U, 255U, 255U};
                c1 = {250U, 212U, 72U, 255U};
                smoke_a = {236U, 242U, 255U, 255U};
                smoke_b = {252U, 252U, 255U, 255U};
                break;
            case TrackTheme::Beach:
            case TrackTheme::Islands:
                c0 = {248U, 112U, 84U, 255U};
                c1 = {246U, 224U, 152U, 255U};
                smoke_a = {232U, 212U, 166U, 255U};
                smoke_b = {248U, 236U, 204U, 255U};
                break;
            case TrackTheme::Desert:
                c0 = {78U, 164U, 72U, 255U};
                c1 = {224U, 174U, 98U, 255U};
                smoke_a = {214U, 174U, 116U, 255U};
                smoke_b = {236U, 206U, 156U, 255U};
                break;
            default:
                c0 = {246U, 224U, 68U, 255U};
                c1 = {236U, 98U, 146U, 255U};
                break;
        }
    } else if (prop.kind == kDestructibleTireStack) {
        c0 = {32U, 34U, 40U, 255U};
        c1 = {82U, 86U, 96U, 255U};
        debris_count = 11U;
        smoke_count = 6;
        smoke_a = {104U, 108U, 118U, 255U};
        smoke_b = {198U, 204U, 214U, 255U};
    } else if (prop.kind == kDestructibleSponsorBoard) {
        c0 = {248U, 206U, 42U, 255U};
        c1 = {226U, 42U, 36U, 255U};
        debris_count = 10U;
        smoke_count = 3;
        smoke_a = {216U, 220U, 228U, 255U};
        smoke_b = {244U, 246U, 250U, 255U};
    } else if (prop.kind == kDestructibleFuelDrum) {
        c0 = {255U, 168U, 36U, 255U};
        c1 = {224U, 42U, 34U, 255U};
        debris_count = 14U;
        smoke_count = 8;
        smoke_a = {252U, 126U, 32U, 255U};
        smoke_b = {74U, 76U, 84U, 255U};
    }

    // Use a local deterministic RNG seeded from prop geometry so visual-only debris never perturbs rollback state.rng.
    const wope::u64 debris_seed = wope::mix_seed_u64(
        static_cast<wope::u64>(static_cast<wope::u32>(static_cast<wope::i32>(prop.pos.x * 16.0F))) ^
        (static_cast<wope::u64>(static_cast<wope::u32>(static_cast<wope::i32>(prop.pos.y * 16.0F)))
         << 20U) ^
        (static_cast<wope::u64>(prop.kind) << 44U) ^ 0xD3B415F12026ULL);
    wope::DeterministicRng debris_rng{debris_seed};
    const wope::f32 speed_min = (prop.kind == kDestructibleFuelDrum) ? 38.0F : 24.0F;
    const wope::f32 speed_max = speed_min + 37.0F;
    state.fx_particles.emit_radial_burst(
        prop.layer, prop.pos, c0, c1, debris_count, speed_min, speed_max, 0.52F,
        0.52F + 0.04F * static_cast<wope::f32>(debris_count), debris_rng, 3U, car_vel * 0.25F);

    // Rising 2D smoke puffs for crates, tire stacks, sponsor boards, and fuel drums.
    for (int s = 0; s < smoke_count; ++s) {
        const wope::f32 sx = (static_cast<wope::f32>((s * 13) % 11) - 5.0F) * 2.4F;
        const wope::f32 sy = -14.0F - static_cast<wope::f32>(s) * 4.5F;
        const wope::Vec2 offset{static_cast<wope::f32>((s * 7) % 9) - 4.0F,
                                static_cast<wope::f32>((s * 5) % 7) - 3.0F};
        add_fx(state, prop.pos + offset, (s & 1) == 0 ? smoke_a : smoke_b,
               0.85F + 0.10F * static_cast<wope::f32>(s), (s % 2 == 0) ? 4U : 3U,
               car_vel * 0.08F + wope::Vec2{sx, sy}, prop.layer);
    }
}

[[nodiscard]] bool is_valid_bird_perch(const TrackData& track, const SplineSample& smp,
                                       wope::Vec2 pos) noexcept {
    if (smp.is_bridge || smp.layer != kTrackLayerGround) {
        return false;
    }
    if (track.has_overpass) {
        const wope::f32 clear_sq =
            (track.corridor_half_width + 12.0F) * (track.corridor_half_width + 12.0F);
        for (const auto& os : track.samples) {
            if (os.layer == kTrackLayerOverpass && wope::distance_sq(pos, os.pos) < clear_sq) {
                return false;
            }
        }
    }
    const TrackTheme theme = track.palette.theme;
    if ((theme == TrackTheme::Islands || theme == TrackTheme::Beach) &&
        track.land_signed_distance(pos) > -2.0F) {
        return false;
    }
    if ((theme == TrackTheme::Park || theme == TrackTheme::Forest || theme == TrackTheme::Desert) &&
        !track.feature_zones.empty() && track.feature_signed_distance(pos) < 4.0F) {
        return false;
    }
    return true;
}

void seed_ambient_birds(RaceStateComponent& state, const TrackData* track,
                        wope::DeterministicRng& rng) {
    state.birds.clear();
    if (track == nullptr || track->samples.empty() || track->total_length <= 50.0F) {
        return;
    }

    const TrackTheme theme = track->palette.theme;
    if (theme == TrackTheme::Galaxy || theme == TrackTheme::Volcano) {
        return;
    }

    const WeatherParams wp = get_weather_params(state.weather);
    const wope::u32 perched_count =
        (theme == TrackTheme::Clouds) ? 0U : wp.perched_bird_count;
    const wope::u32 sky_count =
        (theme == TrackTheme::Clouds) ? (wp.sky_bird_count + 4U) : wp.sky_bird_count;

    // Perched ground birds along grass/runoff edges near the racing line (sheltered in Rain).
    for (wope::u32 i = 0U; i < perched_count; ++i) {
        const wope::f32 frac =
            (static_cast<wope::f32>(i) + 0.35F + rng.next_unit_f32() * 0.35F) /
            static_cast<wope::f32>(perched_count);
        const SplineSample smp = track->sample_at_distance(frac * track->total_length);
        const wope::f32 side = (i & 1U) == 0U ? 1.0F : -1.0F;
        const wope::f32 dist = track->road_half_width + 6.0F + rng.next_unit_f32() * 24.0F;
        const wope::Vec2 pos = smp.pos + smp.normal * (side * dist);
        if (!is_valid_bird_perch(*track, smp, pos)) {
            continue;
        }
        state.birds.push_back(AmbientBird{
            .pos = pos,
            .vel = {0.0F, 0.0F},
            .flap_phase = rng.next_unit_f32() * kTwoPi,
            .altitude = 0.0F,
            .peck_timer = rng.next_unit_f32() * 2.5F,
            .state = BirdState::Perched,
            .crossing = false,
            .tint = static_cast<wope::u8>((theme == TrackTheme::Beach || theme == TrackTheme::Islands)
                                              ? 0U
                                              : (i % 3U)),
        });
    }

    // Sky birds crossing the map continuously overhead.
    for (wope::u32 i = 0U; i < sky_count; ++i) {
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
            .tint = static_cast<wope::u8>((theme == TrackTheme::Beach || theme == TrackTheme::Islands)
                                              ? 0U
                                              : (i % 2U)),
        });
    }
}

void apply_car_damage(entt::registry& registry, entt::entity entity, CarPhysicsComponent& phys,
                      wope::f32 damage, bool suppress_sfx, wope::EventBus& events) {
    if (phys.destroyed || damage <= 0.0F) {
        return;
    }
    if (const auto* timing = registry.try_get<RacerTimingComponent>(entity);
        timing != nullptr && timing->finished) {
        return;
    }
    phys.health = std::max(0.0F, phys.health - damage);
    if (phys.health <= 0.0F) {
        phys.health = 0.0F;
        phys.destroyed = true;
        phys.explosion_timer = kExplosionDuration;
        phys.ers_active = false;
        if (auto* timing = registry.try_get<RacerTimingComponent>(entity);
            timing != nullptr && !timing->finished) {
            timing->dnf = true;
            timing->finished = false;
        }
        wope::Vec2 burst_pos{0.0F, 0.0F};
        bool has_pos = false;
        if (const auto* tf = registry.try_get<wope::components::TransformComponent>(entity)) {
            burst_pos = {tf->position.x, tf->position.y};
            has_pos = true;
        }
        if (!suppress_sfx) {
            SfxEvent ev{.id = SfxId::Explosion, .pitch_hint = 1.0F};
            ev.has_pos = has_pos;
            ev.world_pos = burst_pos;
            events.enqueue<SfxEvent>(ev);
        }
    }
}

[[nodiscard]] bool is_side_effects_suppressed(const entt::registry& registry) {
    const auto* state = wope::ecs::find_singleton<RaceStateComponent>(registry);
    return (state != nullptr) ? state->suppress_side_effects : false;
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
    const WeatherParams wp = get_weather_params(race_state.weather);
    char header[160]{};
    std::snprintf(header, sizeof(header), "=== FINAL CLASSIFICATION: %s [%s] (%u LAPS) ===",
                  track.name != nullptr ? track.name : "CIRCUIT", wp.name, race_state.total_laps);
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
    const entt::entity state_e = wope::ecs::find_singleton_entity<RaceStateComponent>(registry);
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

    std::array<wope::ecs::SortedEntity<wope::u32>, kCarCount> ordered_buf{};
    const wope::usize ordered_count = wope::ecs::collect_sorted_entities<CarIdentityComponent>(
        registry, ordered_buf,
        [](entt::entity, const CarIdentityComponent& id) noexcept { return id.car_index; });
    const std::span<const wope::ecs::SortedEntity<wope::u32>> ordered{ordered_buf.data(),
                                                                      ordered_count};

    struct OtherCar {
        entt::entity entity{entt::null};
        wope::Vec2 pos{};
        wope::f32 spline_s{0.0F};
        wope::f32 signed_offset{0.0F};
        wope::f32 forward_speed{0.0F};
        wope::u8 layer{kTrackLayerGround};
    };

    std::array<OtherCar, kCarCount> cars{};
    wope::usize car_count = 0U;
    for (const auto& entry : ordered) {
        const entt::entity e = entry.entity;
        if (!registry.all_of<wope::components::TransformComponent, CarPhysicsComponent>(e) ||
            car_count >= kCarCount) {
            continue;
        }
        const auto& tf = registry.get<wope::components::TransformComponent>(e);
        const auto& p_comp = registry.get<CarPhysicsComponent>(e);
        const wope::Vec2 p{tf.position.x, tf.position.y};
        const TrackQueryResult q = track_->sample_at(p, p_comp.layer);
        cars[car_count++] = OtherCar{
            .entity = e,
            .pos = p,
            .spline_s = q.spline_s,
            .signed_offset = q.signed_offset,
            .forward_speed = p_comp.forward_speed,
            .layer = p_comp.layer,
        };
    }

    auto wrap_ds = [&](wope::f32 ds) noexcept -> wope::f32 {
        return wope::wrapped_delta(0.0F, ds, track_->total_length);
    };

    const WeatherType weather = resolve_race_weather(registry);
    const WeatherParams wp = get_weather_params(weather);
    const bool is_wet = (weather == WeatherType::Rain);

    // Maximum cornering speed derived from CarPhysicsSystem yaw rate (2.95 rad/s), grip, and weather.
    auto max_corner_speed = [&](wope::f32 abs_curv, wope::f32 pace, bool on_ice) noexcept -> wope::f32 {
        const wope::f32 weather_corner = on_ice ? (is_wet ? 0.88F : wp.ai_corner_mult)
                                                : wp.ai_corner_mult;
        const wope::f32 cap = (on_ice ? 185.0F : 215.0F) * wp.max_speed_mult;
        if (abs_curv < 0.0022F) {
            return cap;
        }
        // Physical steering-limited speed: v ≈ ω_eff / κ; blend tighter on hairpins, wet, & ice.
        const wope::f32 grip_limit = (on_ice ? 1.95F : 2.34F) * weather_corner / abs_curv;
        const wope::f32 lat_limit = (on_ice ? 11.2F : 16.4F) * weather_corner / std::sqrt(abs_curv);
        const wope::f32 raw = std::min(grip_limit, lat_limit);
        return std::clamp(raw * std::clamp(pace, 0.85F, 1.04F),
                          (on_ice || is_wet) ? 42.0F : 60.0F, cap);
    };

    for (const auto& entry : ordered) {
        const entt::entity entity = entry.entity;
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
        const TrackQueryResult q = track_->sample_at(pos, phys.layer);
        const wope::f32 speed = std::max(0.0F, phys.forward_speed);
        const bool on_ice = track_->palette.is_ice_track || q.surface == SurfaceType::Ice;
        const bool on_road = (phys.surface == SurfaceType::Asphalt || phys.surface == SurfaceType::Ice);

        // Stuck-car reverse recovery.
        if (ai.recovery_timer > 0.0F) {
            ai.recovery_timer = std::max(0.0F, ai.recovery_timer - dt);
            input.throttle = 0.0F;
            input.brake = 1.0F;
            input.steer = ai.recovery_steer;
            input.ers = false;
            continue;
        }

        if (phys.forward_speed < 18.0F && !on_road) {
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

        // Speed-adaptive lookahead (slightly longer on ice/wet for earlier turn-in).
        const wope::f32 look_dist = (on_ice || is_wet)
                                        ? std::clamp(28.0F + speed * 0.22F, 28.0F, 62.0F)
                                        : std::clamp(24.0F + speed * 0.17F, 24.0F, 52.0F);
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
        // Braking capability scales with surface & weather (longer wet/ice braking distances).
        const wope::f32 brake_decel = (on_ice ? 112.0F : 202.0F) * wp.ai_brake_mult;
        wope::f32 immediate_curv = std::abs(track_->sample_at_distance(q.spline_s + 10.0F).curvature);
        wope::f32 target_speed =
            ((on_ice ? 175.0F : 185.0F) * wp.max_speed_mult) +
            (phys.ers_energy > 0.14F ? 28.0F : 0.0F) + phys.slipstream_factor * 14.0F;
        target_speed *= std::clamp(effective_pace, 0.88F, 1.04F);

        for (const wope::f32 dist : probe_dists) {
            const wope::f32 c = std::abs(track_->sample_at_distance(q.spline_s + dist).curvature);
            if (dist <= 34.0F && c > immediate_curv) {
                immediate_curv = c;
            }
            const wope::f32 v_corner = max_corner_speed(c, effective_pace, on_ice);
            const wope::f32 brake_dist = std::max(0.0F, dist - 8.0F);
            const wope::f32 v_allowed = std::sqrt(v_corner * v_corner + 2.0F * brake_decel * brake_dist);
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
        bool blocked_ahead = false;
        wope::f32 blocker_speed = 999.0F;
        for (wope::usize oi = 0U; oi < car_count; ++oi) {
            const auto& other = cars[oi];
            if (other.entity == entity ||
                !cars_on_same_road_span(phys.layer, q.spline_s, other.layer, other.spline_s,
                                        track_->total_length, 96.0F)) {
                continue;
            }
            const wope::f32 ds = wrap_ds(other.spline_s - q.spline_s);
            const wope::f32 lat_gap = std::abs(other.signed_offset - q.signed_offset);

            if (ds > 2.0F && ds < 26.0F && lat_gap < 13.5F) {
                blocked_ahead = true;
                if (other.forward_speed > 20.0F) {
                    const wope::f32 gap_allowance = (ds > 16.0F) ? 6.0F : -6.0F;
                    blocker_speed = std::min(blocker_speed, other.forward_speed + gap_allowance);
                }
            }

            if (std::abs(ds) <= 10.0F && lat_gap < 18.0F) {
                // Leave a car's width when wheel-to-wheel so cars do not turn into each other.
                const wope::f32 push_sign = (q.signed_offset >= other.signed_offset) ? 1.0F : -1.0F;
                const wope::f32 safe_lane =
                    std::clamp(other.signed_offset + push_sign * 15.5F, -lane_limit, lane_limit);
                if (!has_traffic_lane || std::abs(ds) < nearest_ahead) {
                    nearest_ahead = std::abs(ds);
                    traffic_lane = safe_lane;
                    has_traffic_lane = true;
                    towing = false;
                }
            } else if (ds > 38.0F && ds < 76.0F && lat_gap < 15.0F && immediate_curv < 0.012F &&
                       other.forward_speed >= speed - 18.0F) {
                // Draft behind the car ahead to gain slipstream speed.
                if (ds < nearest_ahead) {
                    nearest_ahead = ds;
                    traffic_lane = other.signed_offset;
                    has_traffic_lane = true;
                    towing = true;
                }
            } else if (ds > 10.0F && ds <= 38.0F && ds < nearest_ahead && lat_gap < 16.5F) {
                nearest_ahead = ds;
                towing = false;
                // Evaluate clearance on both left and right sides of the car ahead.
                const wope::f32 left_room = lane_limit + other.signed_offset;
                const wope::f32 right_room = lane_limit - other.signed_offset;
                bool left_blocked = false;
                bool right_blocked = false;
                for (wope::usize bj = 0U; bj < car_count; ++bj) {
                    const auto& blocker = cars[bj];
                    if (blocker.entity == entity || blocker.entity == other.entity ||
                        !cars_on_same_road_span(phys.layer, q.spline_s, blocker.layer,
                                                blocker.spline_s, track_->total_length, 96.0F)) {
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
        wope::f32 slip_ang = 0.0F;
        if (phys.forward_speed > 25.0F && wope::length_sq(phys.velocity) > 625.0F) {
            const wope::f32 vel_angle = std::atan2(phys.velocity.y, phys.velocity.x);
            slip_ang = std::clamp(wrap_angle(vel_angle - phys.heading), -0.45F, 0.45F);
        }
        const wope::f32 slip_comp = std::max(on_ice ? 0.45F : 0.15F, wp.ai_slip_comp);
        const wope::f32 angle_err = wrap_angle(target_angle - phys.heading - slip_ang * slip_comp);

        input.steer = std::clamp(angle_err * 3.45F, -1.0F, 1.0F);

        // Mild speed trim only for large heading corrections so corners stay fast.
        const wope::f32 turn_penalty = std::clamp(1.0F - std::max(0.0F, std::abs(angle_err) - 0.12F) * 0.22F,
                                                  0.72F, 1.0F);
        target_speed = std::clamp(target_speed * turn_penalty,
                                  (on_ice || is_wet) ? 42.0F : 62.0F, 220.0F);
        if (blocked_ahead && blocker_speed < target_speed) {
            target_speed = std::max(30.0F, blocker_speed);
        }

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

        // Deploy ERS aggressively on corner exits, straights, and overtaking moves; cautious in wet/ice.
        const bool straight_enough = immediate_curv < 0.0075F && std::abs(angle_err) < 0.24F;
        const bool corner_exit_boost = immediate_curv < 0.0115F && speed < 172.0F &&
                                       target_speed > speed + 14.0F && std::abs(angle_err) < 0.26F;
        const bool overtaking_boost = (has_traffic_lane || phys.slipstream_factor > 0.05F) &&
                                      immediate_curv < 0.010F && std::abs(angle_err) < 0.26F;
        const bool traction_ers_ok =
            (!on_ice && !is_wet) ||
            (immediate_curv < 0.0055F && std::abs(angle_err) < 0.16F &&
             std::abs(phys.lateral_speed) < wp.ai_ers_lat_limit);
        input.ers = (!blocked_ahead && on_road && input.throttle > 0.75F && phys.ers_energy > 0.14F &&
                     traction_ers_ok && (straight_enough || corner_exit_boost || overtaking_boost));
    }
}

CarPhysicsSystem::CarPhysicsSystem(const TrackData* track, wope::EventBus& events)
    : track_(track), events_(events) {}

void CarPhysicsSystem::update(entt::registry& registry, wope::f32 dt) {
    if (track_ == nullptr || track_->samples.empty() || dt <= 0.0F) {
        return;
    }

    const bool suppress_sfx = is_side_effects_suppressed(registry);
    const WeatherType weather = resolve_race_weather(registry);
    const WeatherParams wp = get_weather_params(weather);
    std::array<wope::ecs::SortedEntity<wope::u32>, kCarCount> ordered_buf{};
    const wope::usize ordered_count = wope::ecs::collect_sorted_entities<CarIdentityComponent>(
        registry, ordered_buf,
        [](entt::entity, const CarIdentityComponent& id) noexcept { return id.car_index; });
    const std::span<const wope::ecs::SortedEntity<wope::u32>> ordered{ordered_buf.data(),
                                                                      ordered_count};

    struct CarState {
        entt::entity entity{entt::null};
        wope::Vec2 pos{};
        wope::Vec2 fwd{};
        bool is_player{false};
        wope::u8 layer{kTrackLayerGround};
        wope::f32 spline_s{0.0F};
    };

    std::array<CarState, kCarCount> snapshot{};
    wope::usize snapshot_count = 0U;
    for (const auto& entry : ordered) {
        const entt::entity e = entry.entity;
        if (!registry.all_of<wope::components::TransformComponent, CarPhysicsComponent,
                             CarIdentityComponent>(e) ||
            snapshot_count >= kCarCount) {
            continue;
        }
        const auto& tf = registry.get<wope::components::TransformComponent>(e);
        const auto& phys = registry.get<CarPhysicsComponent>(e);
        const auto& id = registry.get<CarIdentityComponent>(e);
        const wope::Vec2 snap_pos{tf.position.x, tf.position.y};
        snapshot[snapshot_count++] = CarState{
            .entity = e,
            .pos = snap_pos,
            .fwd = wope::angle_to_vec2(phys.heading),
            .is_player = id.is_player,
            .layer = phys.layer,
            .spline_s = track_->sample_at(snap_pos, phys.layer).spline_s,
        };
    }

    std::array<entt::entity, kCarCount> entity_buf{};
    wope::usize entity_count = 0U;

    auto maybe_transition_layer = [&](wope::Vec2 p, wope::u8& layer) noexcept {
        if (!track_->has_overpass) {
            layer = kTrackLayerGround;
            return;
        }
        const TrackQueryResult lq = track_->sample_at(p, layer);
        if (lq.layer != layer && std::abs(lq.signed_offset) <= track_->corridor_half_width) {
            layer = lq.layer;
        }
    };

    for (const auto& entry : ordered) {
        const entt::entity entity = entry.entity;
        if (!registry.all_of<wope::components::TransformComponent, CarIdentityComponent,
                             CarInputComponent, CarPhysicsComponent>(entity)) {
            continue;
        }
        if (entity_count < kCarCount) {
            entity_buf[entity_count++] = entity;
        }
        auto& tf = registry.get<wope::components::TransformComponent>(entity);
        const auto& id = registry.get<CarIdentityComponent>(entity);
        const auto& input = registry.get<CarInputComponent>(entity);
        auto& phys = registry.get<CarPhysicsComponent>(entity);

        phys.hit_cooldown = std::max(0.0F, phys.hit_cooldown - dt);
        phys.kerb_sfx_cooldown = std::max(0.0F, phys.kerb_sfx_cooldown - dt);
        phys.ers_sfx_cooldown = std::max(0.0F, phys.ers_sfx_cooldown - dt);
        phys.wet_spray_sfx_cooldown = std::max(0.0F, phys.wet_spray_sfx_cooldown - dt);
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
            maybe_transition_layer(next_pos, phys.layer);
            continue;
        }

        const wope::Vec2 pos{tf.position.x, tf.position.y};
        maybe_transition_layer(pos, phys.layer);
        const TrackQueryResult q = track_->sample_at(pos, phys.layer);
        phys.surface = q.surface;

        SurfaceParams surf = get_surface_params(q.surface);
        surf.max_speed *= wp.max_speed_mult;
        surf.accel *= wp.accel_mult;
        surf.lateral_grip *=
            (q.surface == SurfaceType::Ice) ? wp.ice_lateral_grip_mult : wp.lateral_grip_mult;
        surf.drag *= wp.drag_mult;
        surf.brake_decel *= wp.brake_mult;

        wope::Vec2 fwd = wope::angle_to_vec2(phys.heading);
        wope::Vec2 right{-fwd.y, fwd.x};

        // Slipstream drafting check (same road span only, continuous across ramp seams).
        wope::f32 slipstream = 0.0F;
        for (wope::usize si = 0U; si < snapshot_count; ++si) {
            const auto& other = snapshot[si];
            if (other.entity == entity ||
                !cars_on_same_road_span(phys.layer, q.spline_s, other.layer, other.spline_s,
                                        track_->total_length, 96.0F)) {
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
        slipstream = std::clamp(slipstream * wp.slipstream_mult, 0.0F, 1.35F);
        phys.slipstream_factor = slipstream;

        // Holding ERS boost implies full throttle so players never need to press both gas and ERS.
        const wope::f32 effective_throttle = input.ers ? 1.0F : input.throttle;

        // ERS boost energy & recharge (cooler Cloudy/Rain air improves MGU-K cooling).
        // Holding ERS drains smoothly to empty and blocks recharging until released.
        const bool can_boost =
            phys.ers_active ? (phys.ers_energy > 0.0F) : (phys.ers_energy > 0.05F);
        const bool want_ers = input.ers && effective_throttle > 0.2F && can_boost;
        if (want_ers) {
            const bool just_activated = !phys.ers_active;
            phys.ers_active = true;
            phys.ers_energy = std::max(0.0F, phys.ers_energy - 0.42F * wp.ers_drain_mult * dt);
            if (!suppress_sfx && id.is_player && just_activated && phys.ers_sfx_cooldown <= 0.0F) {
                phys.ers_sfx_cooldown = 0.45F;
                events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::ErsBoost, .pitch_hint = 1.0F});
            }
        } else {
            phys.ers_active = false;
            if (!input.ers) {
                const wope::f32 recharge = (0.10F + input.brake * 0.28F) * wp.ers_recharge_mult;
                phys.ers_energy = std::min(1.0F, phys.ers_energy + recharge * dt);
            }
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
                v_fwd = std::max(0.0F, v_fwd - input.brake * surf.brake_decel * dt);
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

        // Reconstruct world velocity BEFORE applying yaw so steering transfers momentum into lateral slip.
        const wope::Vec2 pre_turn_vel = fwd * v_fwd + right * v_lat;

        // Speed-scaled steering.
        const wope::f32 speed_abs = std::abs(v_fwd);
        const wope::f32 low_speed_scale = std::clamp(speed_abs / 35.0F, 0.0F, 1.0F);
        const wope::f32 high_speed_damp = 1.0F - 0.18F * std::clamp(speed_abs / 210.0F, 0.0F, 1.0F);
        const wope::f32 rev_sign = v_fwd < -4.0F ? -1.0F : 1.0F;
        phys.heading = wrap_angle(phys.heading +
                                  input.steer * 2.95F * low_speed_scale * high_speed_damp *
                                      rev_sign * dt);

        // Project pre-turn velocity into the new car frame, then damp lateral slip by surface grip.
        fwd = wope::angle_to_vec2(phys.heading);
        right = wope::Vec2{-fwd.y, fwd.x};
        v_fwd = wope::dot(pre_turn_vel, fwd);
        v_lat = wope::dot(pre_turn_vel, right);
        const wope::f32 old_lat = v_lat;
        v_lat *= std::exp(-surf.lateral_grip * dt);

        phys.forward_speed = v_fwd;
        phys.lateral_speed = v_lat;
        phys.velocity = fwd * v_fwd + right * v_lat;
        phys.drifting = std::abs(old_lat) > wp.drift_threshold && speed_abs > 50.0F;
        phys.wrong_way = wope::dot(fwd, q.tangent) < -0.35F && speed_abs > 20.0F;

        if (!suppress_sfx && id.is_player && q.surface == SurfaceType::Kerb && speed_abs > 55.0F &&
            phys.kerb_sfx_cooldown <= 0.0F) {
            phys.kerb_sfx_cooldown = 0.09F;
            events_.enqueue<SfxEvent>(SfxEvent{.id = SfxId::KerbRumble, .pitch_hint = 1.0F});
        }
        if (!suppress_sfx && id.is_player && weather == WeatherType::Rain && phys.drifting &&
            (q.surface == SurfaceType::Asphalt || q.surface == SurfaceType::Kerb ||
             q.surface == SurfaceType::Ice) &&
            phys.wet_spray_sfx_cooldown <= 0.0F) {
            phys.wet_spray_sfx_cooldown = 0.16F;
            events_.enqueue<SfxEvent>(SfxEvent{
                .id = SfxId::WaterSpray,
                .pitch_hint = std::clamp(0.85F + speed_abs / 220.0F, 0.85F, 1.35F),
            });
        }

        // Integrate position, transition elevation layer across ramps, and enforce layer barrier SDF.
        wope::Vec2 next_pos = pos + phys.velocity * dt;
        maybe_transition_layer(next_pos, phys.layer);
        const BarrierQueryResult bq = track_->sample_barrier(next_pos, phys.layer);
        if (bq.signed_distance < phys.collision_radius) {
            const wope::Vec2 inward_n = bq.inward_normal;
            const wope::f32 push = phys.collision_radius - bq.signed_distance;
            next_pos += inward_n * push;

            const wope::f32 out_v = -wope::dot(phys.velocity, inward_n);
            if (out_v > 0.0F) {
                const wope::Vec2 wall_tan{-inward_n.y, inward_n.x};
                const wope::f32 tan_v = wope::dot(phys.velocity, wall_tan);
                phys.velocity = wall_tan * (tan_v * 0.80F) + inward_n * (out_v * 0.15F);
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
        maybe_transition_layer(next_pos, phys.layer);
        tf.position.x = next_pos.x;
        tf.position.y = next_pos.y;
    }

    // Pairwise circle-circle car-to-car collision separation and elastic bounce
    // (same road span only: isolated at crossings, continuous across bridge ramp seams).
    const std::span<const entt::entity> entities{entity_buf.data(), entity_count};
    for (wope::usize i = 0U; i < entities.size(); ++i) {
        for (wope::usize j = i + 1U; j < entities.size(); ++j) {
            auto& tfa = registry.get<wope::components::TransformComponent>(entities[i]);
            auto& tfb = registry.get<wope::components::TransformComponent>(entities[j]);
            auto& pa = registry.get<CarPhysicsComponent>(entities[i]);
            auto& pb = registry.get<CarPhysicsComponent>(entities[j]);
            if (pa.layer != pb.layer) {
                const wope::f32 sa =
                    track_->sample_at({tfa.position.x, tfa.position.y}, pa.layer).spline_s;
                const wope::f32 sb =
                    track_->sample_at({tfb.position.x, tfb.position.y}, pb.layer).spline_s;
                if (!cars_on_same_road_span(pa.layer, sa, pb.layer, sb, track_->total_length,
                                            48.0F)) {
                    continue;
                }
            }
            const auto& ida = registry.get<CarIdentityComponent>(entities[i]);
            const auto& idb = registry.get<CarIdentityComponent>(entities[j]);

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

            // Keep both separated cars cleanly inside their active layer's visible barrier SDF.
            for (const auto pair_e : {entities[i], entities[j]}) {
                auto& ptf = registry.get<wope::components::TransformComponent>(pair_e);
                auto& pph = registry.get<CarPhysicsComponent>(pair_e);
                maybe_transition_layer({ptf.position.x, ptf.position.y}, pph.layer);
                const BarrierQueryResult pbq =
                    track_->sample_barrier({ptf.position.x, ptf.position.y}, pph.layer);
                if (pbq.signed_distance < pph.collision_radius) {
                    const wope::f32 ppush = pph.collision_radius - pbq.signed_distance;
                    ptf.position.x += pbq.inward_normal.x * ppush;
                    ptf.position.y += pbq.inward_normal.y * ppush;
                }
                ptf.position.x = std::clamp(ptf.position.x, pph.collision_radius,
                                            static_cast<wope::f32>(kTrackWidth) - pph.collision_radius);
                ptf.position.y = std::clamp(ptf.position.y, pph.collision_radius,
                                            static_cast<wope::f32>(kTrackHeight) - pph.collision_radius);
                maybe_transition_layer({ptf.position.x, ptf.position.y}, pph.layer);
            }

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
                        apply_car_damage(registry, entities[i], pa, dmg, suppress_sfx, events_);
                        apply_car_damage(registry, entities[j], pb, dmg, suppress_sfx, events_);
                    }
                }
            }
        }
    }

    // Destructible trackside props (canonical order, deterministic, same layer only).
    if (auto* state_ptr = wope::ecs::find_singleton<RaceStateComponent>(registry);
        state_ptr != nullptr) {
        auto& state = *state_ptr;

        const wope::usize prop_count = track_->destructibles.size();
        if (prop_count > 0U) {
            if (state.destructibles_broken.size() != prop_count) {
                state.destructibles_broken.assign(prop_count, 0U);
            }
            for (const entt::entity e : entities) {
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
                    if (prop.layer != phys.layer) {
                        continue;
                    }
                    const wope::f32 hit_r = prop.radius + phys.collision_radius;
                    if (wope::distance_sq(cpos, prop.pos) <= hit_r * hit_r) {
                        state.destructibles_broken[pi] = 1U;
                        phys.velocity = phys.velocity * 0.96F;
                        const wope::Vec2 fwd = wope::angle_to_vec2(phys.heading);
                        phys.forward_speed = wope::dot(phys.velocity, fwd);
                        if (!suppress_sfx) {
                            spawn_prop_debris(state, prop, phys.velocity,
                                              track_->palette.theme);
                            const wope::f32 break_pitch =
                                (prop.kind == kDestructibleFuelDrum)
                                    ? 0.62F
                                    : ((prop.kind == kDestructibleCrate ||
                                        prop.kind == kDestructibleTireStack)
                                           ? 0.85F
                                           : ((prop.kind == kDestructibleSponsorBoard) ? 0.98F
                                                                                       : 1.12F));
                            events_.enqueue<SfxEvent>(SfxEvent{
                                .id = SfxId::PropBreak,
                                .pitch_hint = break_pitch,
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
    std::array<wope::ecs::SortedEntity<wope::u32>, kCarCount> ordered_buf{};
    const wope::usize ordered_count = wope::ecs::collect_sorted_entities<CarIdentityComponent>(
        registry, ordered_buf,
        [](entt::entity, const CarIdentityComponent& id) noexcept { return id.car_index; });
    const std::span<const wope::ecs::SortedEntity<wope::u32>> ordered{ordered_buf.data(),
                                                                      ordered_count};

    for (const auto& sorted_car : ordered) {
        const entt::entity entity = sorted_car.entity;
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

        wope::u8 car_layer = kTrackLayerGround;
        if (const auto* ph = registry.try_get<CarPhysicsComponent>(entity); ph != nullptr) {
            car_layer = ph->layer;
        }
        const wope::f32 prev_s = timing.curr_spline_s;
        const wope::f32 curr_s =
            track_->sample_at({tf.position.x, tf.position.y}, car_layer).spline_s;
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
    state.fx_particles.update(dt, 2.2F);

    auto view = registry.view<wope::components::TransformComponent,
                              wope::components::SpriteComponent, CarIdentityComponent,
                              CarPhysicsComponent>();
    for (auto entity : view) {
        const auto& tf = view.get<wope::components::TransformComponent>(entity);
        auto& sprite = view.get<wope::components::SpriteComponent>(entity);
        const auto& id = view.get<CarIdentityComponent>(entity);
        const auto& phys = view.get<CarPhysicsComponent>(entity);

        sprite.visible = !(phys.destroyed && phys.explosion_timer < kExplosionDuration * 0.85F);
        sprite.sort_layer = (phys.layer == kTrackLayerOverpass) ? 20 : 0;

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
            const bool is_ice_track = (track_ != nullptr && track_->palette.is_ice_track);
            const bool is_rain = (state.weather == WeatherType::Rain);
            const wope::f32 speed_abs = std::abs(phys.forward_speed);
            if (phys.drifting &&
                (phys.surface == SurfaceType::Asphalt || phys.surface == SurfaceType::Ice)) {
                const bool far_enough = !last_skid_valid_[ci] ||
                                        wope::distance_sq(pos, last_skid_pos_[ci]) >= (2.6F * 2.6F);
                if (far_enough) {
                    const wope::Color skid_col =
                        phys.surface == SurfaceType::Ice
                            ? wope::Color{222U, 240U, 252U, 255U}
                            : (is_rain ? wope::Color{84U, 108U, 130U, 255U}
                                       : wope::Color{24U, 26U, 30U, 255U});
                    add_skid(state, rear_l, skid_col, 9999.0F, 2U, phys.layer);
                    add_skid(state, rear_r, skid_col, 9999.0F, 2U, phys.layer);
                    if (phys.surface == SurfaceType::Ice) {
                        add_fx(state, rear_l, {234U, 248U, 255U, 255U}, 0.30F, 2U, {0.0F, 0.0F},
                               phys.layer);
                        add_fx(state, rear_r, {234U, 248U, 255U, 255U}, 0.30F, 2U, {0.0F, 0.0F},
                               phys.layer);
                    }
                    last_skid_pos_[ci] = pos;
                    last_skid_valid_[ci] = true;
                }
            } else if ((phys.surface == SurfaceType::Gravel || phys.surface == SurfaceType::Grass) &&
                       speed_abs > 28.0F) {
                const TrackTheme theme =
                    track_ != nullptr ? track_->palette.theme : TrackTheme::Park;
                wope::Color dust_col =
                    phys.surface == SurfaceType::Gravel ? wope::Color{206U, 190U, 148U, 255U}
                                                        : wope::Color{96U, 144U, 72U, 255U};
                if (is_ice_track) {
                    dust_col = {228U, 242U, 252U, 255U};
                } else if (theme == TrackTheme::Beach || theme == TrackTheme::Desert) {
                    dust_col = {236U, 204U, 134U, 255U};
                } else if (theme == TrackTheme::Volcano) {
                    dust_col = {224U, 98U, 42U, 255U};
                } else if (theme == TrackTheme::Clouds) {
                    dust_col = {244U, 248U, 255U, 255U};
                } else if (theme == TrackTheme::Galaxy) {
                    dust_col = {186U, 114U, 252U, 255U};
                } else if (theme == TrackTheme::Mountains) {
                    dust_col = {144U, 152U, 162U, 255U};
                }
                add_fx(state, rear_l, dust_col, 0.45F, 2U, {0.0F, 0.0F}, phys.layer);
                add_fx(state, rear_r, dust_col, 0.45F, 2U, {0.0F, 0.0F}, phys.layer);
            }
            if (is_rain && speed_abs > 38.0F &&
                (phys.surface == SurfaceType::Asphalt || phys.surface == SurfaceType::Kerb ||
                 phys.surface == SurfaceType::Ice)) {
                const wope::u32 spray_roll = visual_rng_.next_u32();
                const bool emit_spray =
                    phys.drifting || speed_abs > 110.0F || ((spray_roll & 1U) == 0U);
                if (emit_spray) {
                    const wope::f32 back_spd = 18.0F + speed_abs * 0.16F;
                    const wope::f32 spread = (visual_rng_.next_unit_f32() - 0.5F) * 18.0F;
                    const wope::Vec2 spray_vel = -fwd * back_spd + right * spread;
                    const wope::Color spray_hi =
                        (spray_roll & 2U) == 0U ? wope::Color{210U, 238U, 255U, 255U}
                                                : wope::Color{154U, 204U, 240U, 255U};
                    const wope::u8 spray_sz = (phys.drifting || speed_abs > 135.0F) ? 2U : 1U;
                    const wope::f32 spray_life = phys.drifting ? 0.34F : 0.24F;
                    add_fx(state, rear_l - fwd * 2.0F, spray_hi, spray_life, spray_sz, spray_vel,
                           phys.layer);
                    add_fx(state, rear_r - fwd * 2.0F, spray_hi, spray_life, spray_sz,
                           -fwd * back_spd - right * spread, phys.layer);
                }
            }
            if (phys.ers_active) {
                const wope::Color spark =
                    (visual_rng_.next_u32() & 1U) == 0U ? wope::Color{255U, 186U, 42U, 255U}
                                                        : wope::Color{64U, 232U, 255U, 255U};
                add_fx(state, pos - fwd * 10.5F, spark, 0.22F, 2U, {0.0F, 0.0F}, phys.layer);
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
                    add_fx(state, spawn, smoke_col, critical ? 0.65F : 0.48F, sz, drift,
                           phys.layer);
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
                    add_fx(state, spawn, ecol, life, sz, evel, phys.layer);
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
                       ember ? 0.36F : 0.95F, ember ? 2U : 4U, drift, phys.layer);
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
            if (auto* cam = registry.try_get<wope::components::CameraComponent>(camera_entity_);
                cam != nullptr) {
                const wope::f32 speed = wope::length(phys.velocity);
                const wope::f32 min_z = std::max(0.05F, cam->min_zoom);
                const wope::f32 max_z = std::max(min_z, cam->max_zoom);
                const wope::f32 next_zoom = follow.snap_next_frame
                                                ? compute_speed_camera_zoom(speed)
                                                : step_speed_camera_zoom(cam->zoom, speed, dt);
                cam->zoom = std::clamp(next_zoom, min_z, max_z);
            }
        }
    }

    // Ambient crossing sky birds & ground birds startled into flight by nearby Layer 0 cars.
    const WeatherParams vis_wp = get_weather_params(state.weather);
    if (vis_wp.perched_bird_count + vis_wp.sky_bird_count == 0U) {
        if (!state.birds.empty()) {
            state.birds.clear();
        }
    } else if (state.birds.empty() && track_ != nullptr) {
        seed_ambient_birds(state, track_, visual_rng_);
    }

    std::array<wope::Vec2, kCarCount> car_positions{};
    wope::usize car_pos_count = 0U;
    for (auto entity : view) {
        const auto& phys = view.get<CarPhysicsComponent>(entity);
        if (phys.layer != kTrackLayerGround) {
            continue;
        }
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
                    const wope::Vec2 launch_dir = wope::rotate_vec2(dir, spread);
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
                    // Re-perch startled ground bird on valid land away from bridges/water.
                    bool placed = false;
                    for (int attempt = 0; attempt < 16; ++attempt) {
                        const SplineSample smp = track_->sample_at_distance(
                            visual_rng_.next_unit_f32() * track_->total_length);
                        const wope::f32 side = (visual_rng_.next_u32() & 1U) == 0U ? 1.0F : -1.0F;
                        const wope::f32 dist =
                            track_->road_half_width + 6.0F + visual_rng_.next_unit_f32() * 24.0F;
                        const wope::Vec2 cand = smp.pos + smp.normal * (side * dist);
                        if (is_valid_bird_perch(*track_, smp, cand)) {
                            bird.pos = cand;
                            bird.vel = {0.0F, 0.0F};
                            bird.altitude = 0.0F;
                            bird.peck_timer = visual_rng_.next_unit_f32() * 2.0F;
                            bird.state = BirdState::Perched;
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

TrackOverlayRenderSystem::TrackOverlayRenderSystem(wope::Renderer& renderer,
                                                   wope::Vec2 viewport_size,
                                                   const TrackData* track,
                                                   entt::entity state_entity)
    : renderer_(renderer),
      viewport_size_(viewport_size),
      track_(track),
      state_entity_(state_entity) {}

void TrackOverlayRenderSystem::render_ground(entt::registry& registry,
                                             const wope::components::WorldCanvasFrame& frame) {
    if (track_ == nullptr || state_entity_ == entt::null || !registry.valid(state_entity_)) {
        return;
    }

    constexpr wope::f32 kS = kWorldArtScaleF;
    auto to_canvas = [&](wope::Vec2 world_pos) noexcept -> wope::Vec2 {
        return wope::components::snap_to_canvas_grid(world_pos * kS, frame.world_origin);
    };

    const auto& state = registry.get<RaceStateComponent>(state_entity_);
    const WeatherParams wp = get_weather_params(state.weather);
    const bool is_sunny = (state.weather == WeatherType::Sunshine);
    const bool is_rain = (state.weather == WeatherType::Rain);

    // Animated world map tiles (swaying grass blades / flowers, shimmering water, & weather ground cues).
    if (!track_->samples.empty()) {
        constexpr wope::i32 kTile = 16;
        constexpr wope::f32 kTilePx = static_cast<wope::f32>(kTile) * kS;
        const wope::i32 min_tx = std::max(
            0, static_cast<wope::i32>(std::floor((frame.world_origin.x - kTilePx) / kTilePx)));
        const wope::i32 max_tx = std::min(
            static_cast<wope::i32>(kTrackWidth / 16U) - 1,
            static_cast<wope::i32>(
                std::ceil((frame.world_origin.x + frame.canvas_src.w + kTilePx) / kTilePx)));
        const wope::i32 min_ty = std::max(
            0, static_cast<wope::i32>(std::floor((frame.world_origin.y - kTilePx) / kTilePx)));
        const wope::i32 max_ty = std::min(
            static_cast<wope::i32>(kTrackHeight / 16U) - 1,
            static_cast<wope::i32>(
                std::ceil((frame.world_origin.y + frame.canvas_src.h + kTilePx) / kTilePx)));

        const auto& pal = track_->palette;
        const int blade_dr = is_rain ? 8 : (is_sunny ? 28 : 14);
        const int blade_dg = is_rain ? 14 : (is_sunny ? 34 : 18);
        const int blade_db = is_rain ? 16 : (is_sunny ? 18 : 12);
        const wope::Color blade_hi{
            static_cast<wope::u8>(std::min(255, static_cast<int>(pal.turf_a.r) + blade_dr)),
            static_cast<wope::u8>(std::min(255, static_cast<int>(pal.turf_a.g) + blade_dg)),
            static_cast<wope::u8>(std::min(255, static_cast<int>(pal.turf_a.b) + blade_db)), 255U};
        const wope::Color blade_lo{
            static_cast<wope::u8>(std::max(0, static_cast<int>(pal.turf_b.r) - 18)),
            static_cast<wope::u8>(std::max(0, static_cast<int>(pal.turf_b.g) - 18)),
            static_cast<wope::u8>(std::max(0, static_cast<int>(pal.turf_b.b) - 14)), 255U};
        const wope::Color water_glint =
            is_rain ? wope::Color{146U, 198U, 232U, 255U}
                    : (is_sunny ? wope::Color{216U, 246U, 255U, 255U}
                                : wope::Color{170U, 212U, 230U, 255U});

        for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
            for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
                const wope::u32 h =
                    wope::hash_2d(static_cast<wope::u32>(tx), static_cast<wope::u32>(ty));
                const wope::f32 wx = static_cast<wope::f32>(tx * kTile) + 8.0F;
                const wope::f32 wy = static_cast<wope::f32>(ty * kTile) + 8.0F;
                const TrackQueryResult q = track_->sample_at({wx, wy});
                if (is_rain &&
                    (q.surface == SurfaceType::Asphalt || q.surface == SurfaceType::Ice)) {
                    // Animated crisp raindrop splash ripples popping on the wet racing surface.
                    if ((h & 3U) == 0U) {
                        const wope::f32 phase =
                            std::fmod(state.visual_clock * 3.4F + static_cast<wope::f32>(h & 31U) * 0.21F,
                                      1.0F);
                        if (phase < 0.42F) {
                            const wope::f32 ox = static_cast<wope::f32>((h >> 5U) % 12U) + 2.0F;
                            const wope::f32 oy = static_cast<wope::f32>((h >> 9U) % 12U) + 2.0F;
                            const wope::Vec2 cp = to_canvas(
                                {static_cast<wope::f32>(tx * kTile) + ox,
                                 static_cast<wope::f32>(ty * kTile) + oy});
                            const wope::Color splash_col =
                                phase < 0.18F ? wope::Color{202U, 234U, 255U, 255U}
                                              : wope::Color{126U, 174U, 214U, 255U};
                            if (phase < 0.14F) {
                                renderer_.draw_point(cp, splash_col);
                            } else if (phase < 0.28F) {
                                renderer_.draw_circle_outline(cp, 2, splash_col);
                            } else {
                                renderer_.draw_circle_outline(cp, 3, splash_col);
                            }
                        }
                    }
                    continue;
                }
                if (is_sunny && q.surface == SurfaceType::Asphalt) {
                    // Crisp warm sunlit asphalt heat glints on dry racing line.
                    if ((h & 15U) == 0U) {
                        const wope::f32 shimmer = std::sin(
                            state.visual_clock * 3.2F + static_cast<wope::f32>(tx * 5 + ty * 3) * 0.45F);
                        if (shimmer > 0.80F) {
                            const wope::f32 ox = static_cast<wope::f32>((h >> 4U) % 10U) + 2.0F;
                            const wope::f32 oy = static_cast<wope::f32>((h >> 8U) % 10U) + 2.0F;
                            const wope::Vec2 cp = to_canvas(
                                {static_cast<wope::f32>(tx * kTile) + ox,
                                 static_cast<wope::f32>(ty * kTile) + oy});
                            renderer_.draw_rect_filled({cp.x, cp.y, 3.0F, 1.0F},
                                                       {250U, 232U, 152U, 255U});
                        }
                    }
                    continue;
                }
                if (pal.is_ice_track && q.surface == SurfaceType::Ice) {
                    if ((h & 7U) == 0U) {
                        const wope::f32 shimmer = std::sin(
                            state.visual_clock * 2.6F + static_cast<wope::f32>(tx * 3 + ty * 5) * 0.4F);
                        if (shimmer > 0.72F) {
                            const wope::f32 ox = static_cast<wope::f32>((h >> 4U) % 10U) + 2.0F;
                            const wope::f32 oy = static_cast<wope::f32>((h >> 8U) % 10U) + 2.0F;
                            const wope::Vec2 cp = to_canvas(
                                {static_cast<wope::f32>(tx * kTile) + ox,
                                 static_cast<wope::f32>(ty * kTile) + oy});
                            const wope::f32 len = shimmer > 0.88F ? 5.0F : 3.0F;
                            renderer_.draw_rect_filled({cp.x, cp.y, len, 1.0F},
                                                       {236U, 250U, 255U, 255U});
                        }
                    }
                    continue;
                }
                if (q.surface != SurfaceType::Grass ||
                    std::abs(q.signed_offset) <= track_->corridor_half_width + 9.0F) {
                    continue;
                }

                const TrackTheme theme = pal.theme;
                auto draw_water_shimmer = [&]() {
                    if ((h & 3U) != 0U) {
                        return;
                    }
                    const wope::f32 drift = std::fmod(
                        state.visual_clock * 14.0F * wp.wind_speed_mult +
                            static_cast<wope::f32>(h & 15U),
                        12.0F);
                    const wope::f32 pulse = std::sin(
                        state.visual_clock * 3.2F * wp.wind_speed_mult +
                        static_cast<wope::f32>(tx + ty) * 0.7F);
                    if (pulse > 0.25F) {
                        const wope::Vec2 cp = to_canvas(
                            {static_cast<wope::f32>(tx * kTile) + 2.0F + drift * 0.65F, wy});
                        const wope::f32 len = pulse > 0.65F ? 8.0F : 5.0F;
                        renderer_.draw_rect_filled({cp.x, cp.y, len, 1.0F}, water_glint);
                    }
                };

                if (theme == TrackTheme::Islands) {
                    const wope::f32 lsdf = track_->land_signed_distance({wx, wy});
                    if (lsdf > 8.0F) {
                        draw_water_shimmer();
                        continue;
                    }
                    if (lsdf > -12.0F) {
                        continue;  // Sandy beach perimeter.
                    }
                    // Fall through to gentle swaying island grass tufts!
                } else if (theme == TrackTheme::Beach) {
                    const wope::f32 lsdf = track_->land_signed_distance({wx, wy});
                    if (lsdf > 6.0F) {
                        draw_water_shimmer();
                    } else if ((h & 7U) == 0U) {
                        const wope::f32 glint = std::sin(
                            state.visual_clock * 2.8F + static_cast<wope::f32>(tx * 3 + ty * 7) * 0.5F);
                        if (glint > 0.68F) {
                            const wope::Vec2 cp = to_canvas({wx, wy});
                            renderer_.draw_rect_filled({cp.x, cp.y, 2.0F, 1.0F},
                                                       {254U, 246U, 206U, 255U});
                        }
                    }
                    continue;
                } else if (theme == TrackTheme::Volcano) {
                    const wope::f32 fsdf = track_->feature_signed_distance({wx, wy});
                    if (fsdf < -6.0F && (h & 3U) == 0U) {
                        const wope::f32 bubble = std::sin(
                            state.visual_clock * 4.2F + static_cast<wope::f32>(tx * 5 + ty * 3) * 0.7F);
                        if (bubble > 0.45F) {
                            const wope::Vec2 cp = to_canvas({wx, wy});
                            const wope::Color lcol = bubble > 0.78F
                                                         ? wope::Color{255U, 248U, 152U, 255U}
                                                         : wope::Color{255U, 168U, 42U, 255U};
                            renderer_.draw_circle_outline(cp, bubble > 0.78F ? 3 : 2, lcol);
                        }
                    }
                    continue;
                } else if (theme == TrackTheme::Galaxy) {
                    if ((h % 5U) == 0U) {
                        const wope::f32 tw = std::sin(
                            state.visual_clock * 3.4F + static_cast<wope::f32>(tx * 7 + ty * 11) * 0.43F);
                        if (tw > 0.42F) {
                            const wope::f32 ox = static_cast<wope::f32>((h >> 4U) % 10U) + 2.0F;
                            const wope::f32 oy = static_cast<wope::f32>((h >> 8U) % 10U) + 2.0F;
                            const wope::Vec2 cp = to_canvas(
                                {static_cast<wope::f32>(tx * kTile) + ox,
                                 static_cast<wope::f32>(ty * kTile) + oy});
                            const wope::Color scol =
                                (h & 16U) == 0U ? wope::Color{246U, 252U, 255U, 255U}
                                                : ((h & 32U) == 0U
                                                       ? wope::Color{96U, 232U, 255U, 255U}
                                                       : wope::Color{242U, 132U, 255U, 255U});
                            renderer_.draw_rect_filled({cp.x, cp.y, 2.0F, 2.0F}, scol);
                            if (tw > 0.80F) {
                                renderer_.draw_line({cp.x - 2.0F, cp.y}, {cp.x + 3.0F, cp.y}, scol);
                                renderer_.draw_line({cp.x, cp.y - 2.0F}, {cp.x, cp.y + 3.0F}, scol);
                            }
                        }
                    }
                    continue;
                } else if (theme == TrackTheme::Clouds) {
                    if ((h & 3U) == 0U) {
                        const wope::f32 drift = std::fmod(
                            state.visual_clock * 12.0F * wp.wind_speed_mult +
                                static_cast<wope::f32>(h & 15U),
                            14.0F);
                        const wope::Vec2 cp = to_canvas(
                            {static_cast<wope::f32>(tx * kTile) + drift, wy});
                        renderer_.draw_rect_filled({cp.x, cp.y, 7.0F, 2.0F},
                                                   {248U, 252U, 255U, 255U});
                    }
                    continue;
                } else if (theme == TrackTheme::Desert) {
                    if (!track_->feature_zones.empty() &&
                        track_->feature_signed_distance({wx, wy}) < -8.0F) {
                        draw_water_shimmer();
                        continue;
                    }
                    if ((h & 7U) == 0U) {
                        const wope::f32 drift = std::fmod(
                            state.visual_clock * 16.0F * wp.wind_speed_mult +
                                static_cast<wope::f32>(h & 15U),
                            12.0F);
                        const wope::Vec2 cp = to_canvas(
                            {static_cast<wope::f32>(tx * kTile) + drift, wy});
                        renderer_.draw_rect_filled({cp.x, cp.y, 4.0F, 1.0F},
                                                   {246U, 206U, 134U, 255U});
                    }
                    continue;
                } else if (theme == TrackTheme::Mountains) {
                    if ((h & 7U) == 0U) {
                        const wope::f32 glint = std::sin(
                            state.visual_clock * 2.2F + static_cast<wope::f32>(tx + ty * 3) * 0.5F);
                        if (glint > 0.55F) {
                            const wope::Vec2 cp = to_canvas({wx, wy});
                            renderer_.draw_rect_filled({cp.x, cp.y, 3.0F, 1.0F},
                                                       {236U, 244U, 252U, 255U});
                        }
                    }
                    continue;
                } else if (pal.has_water_backdrop) {
                    // Animated shimmering harbor waves outside the Monaco City seawall.
                    if (std::abs(q.signed_offset) > track_->corridor_half_width + 30.0F) {
                        draw_water_shimmer();
                    }
                    continue;
                } else if ((theme == TrackTheme::Park || theme == TrackTheme::Forest) &&
                           !track_->feature_zones.empty() &&
                           track_->feature_signed_distance({wx, wy}) < -4.0F) {
                    draw_water_shimmer();
                    continue;
                }

                if (pal.is_ice_track) {
                    // Gentle twinkling frost glints & wind-blown snow flecks across the snowfield.
                    if ((h % 3U) != 0U) {
                        continue;
                    }
                    const wope::f32 glint = std::sin(state.visual_clock * 2.4F +
                                                     static_cast<wope::f32>(tx) * 0.61F +
                                                     static_cast<wope::f32>(ty) * 0.37F);
                    const wope::f32 drift =
                        std::fmod(state.visual_clock * 7.0F * wp.wind_speed_mult +
                                      static_cast<wope::f32>(h & 15U),
                                  12.0F);
                    const wope::f32 ox = static_cast<wope::f32>((h >> 4U) % 9U) + 2.0F;
                    const wope::f32 oy = static_cast<wope::f32>((h >> 8U) % 9U) + 2.0F;
                    const wope::Vec2 base = to_canvas(
                        {static_cast<wope::f32>(tx * kTile) + ox,
                         static_cast<wope::f32>(ty * kTile) + oy});
                    if (glint > 0.30F) {
                        renderer_.draw_rect_filled({base.x, base.y, 2.0F, 1.0F},
                                                   {244U, 250U, 255U, 255U});
                        if (glint > 0.72F) {
                            renderer_.draw_point({base.x + 2.0F, base.y}, {176U, 214U, 242U, 255U});
                        }
                    }
                    if ((h & 15U) == 0U) {
                        const wope::Vec2 fleck = to_canvas(
                            {static_cast<wope::f32>(tx * kTile) + drift,
                             static_cast<wope::f32>(ty * kTile) + std::fmod(oy + drift * 0.4F, 14.0F)});
                        renderer_.draw_rect_filled({fleck.x, fleck.y, 2.0F, 1.0F},
                                                   {244U, 250U, 255U, 255U});
                    }
                    continue;
                }

                // Wind-swaying grass blade tufts & wildflowers on turf circuits.
                if ((h % 3U) != 0U) {
                    continue;
                }
                const wope::f32 ox = static_cast<wope::f32>((h >> 4U) % 9U) + 3.0F;
                const wope::f32 oy = static_cast<wope::f32>((h >> 8U) % 7U) + 5.0F;
                const wope::Vec2 base = to_canvas(
                    {static_cast<wope::f32>(tx * kTile) + ox,
                     static_cast<wope::f32>(ty * kTile) + oy});

                const wope::f32 wave = std::sin(state.visual_clock * (3.0F * wp.wind_speed_mult) +
                                                static_cast<wope::f32>(tx) * 0.48F +
                                                static_cast<wope::f32>(ty) * 0.26F);
                const wope::f32 sway = wave > 0.35F ? 2.0F : (wave < -0.35F ? -2.0F : 0.0F);

                renderer_.draw_rect_filled({base.x - 2.0F, base.y, 7.0F, 2.0F}, blade_lo);
                renderer_.draw_line({base.x, base.y - 1.0F}, {base.x + sway, base.y - 4.0F},
                                    blade_hi);
                renderer_.draw_line({base.x + 3.0F, base.y - 1.0F},
                                    {base.x + 3.0F + sway, base.y - 4.0F}, blade_hi);
                if ((h & 15U) == 0U) {
                    const wope::Color petal = (h & 16U) == 0U ? wope::Color{246U, 232U, 96U, 255U}
                                                              : wope::Color{246U, 248U, 250U, 255U};
                    renderer_.draw_rect_filled({base.x + 1.0F + sway, base.y - 6.0F, 2.0F, 2.0F},
                                               petal);
                }
            }
        }
    }

    // Permanent tire marks culled strictly to the visible world canvas.
    constexpr wope::Vec2 kCanvasSize{static_cast<wope::f32>(kWorldCanvasWidth),
                                     static_cast<wope::f32>(kWorldCanvasHeight)};
    state.skids.render_layer(kTrackLayerGround, renderer_, frame.world_origin, kCanvasSize, kS);

    // Destructible trackside props (Layer 0) beneath Layer 0 cars.
    draw_destructibles_for_layer(state, frame, kTrackLayerGround);

    // Perched ground birds on grass/runoff beneath cars.
    for (const auto& bird : state.birds) {
        if (bird.state != BirdState::Perched) {
            continue;
        }
        const wope::Vec2 ground = to_canvas(bird.pos);
        if (!wope::components::is_visible_on_canvas(ground, {0.0F, 0.0F}, kCanvasSize, 12.0F * kS)) {
            continue;
        }
        wope::Color body{236U, 240U, 244U, 255U};
        if (bird.tint == 1U) {
            body = {38U, 42U, 50U, 255U};
        } else if (bird.tint == 2U) {
            body = {152U, 108U, 72U, 255U};
        }
        const bool peck = std::fmod(bird.peck_timer, 3.0F) < 0.22F;
        renderer_.draw_rect_filled({ground.x - kS, ground.y + kS, 3.0F * kS, kS},
                                   {24U, 28U, 24U, 255U});
        renderer_.draw_rect_filled({ground.x - kS, ground.y - kS, 2.0F * kS, 2.0F * kS}, body);
        renderer_.draw_rect_filled({ground.x + kS, peck ? ground.y : ground.y - kS, kS, kS},
                                   {242U, 192U, 52U, 255U});
    }

    // Pixel spectators behind viewing fences flanking the start/finish line.
    if (!track_->goal_fences.empty() || !track_->goal_spectators.empty()) {
        bool goal_excited = (state.phase == RacePhase::CheckeredFlag ||
                             state.phase == RacePhase::GridCountdown);
        if (!goal_excited && !track_->samples.empty()) {
            const wope::Vec2 goal_pos = track_->samples.front().pos;
            auto car_view =
                registry.view<wope::components::TransformComponent, CarPhysicsComponent>();
            for (auto entity : car_view) {
                const auto& phys = car_view.get<CarPhysicsComponent>(entity);
                if (phys.destroyed) {
                    continue;
                }
                const auto& tf = car_view.get<wope::components::TransformComponent>(entity);
                if (wope::distance_sq({tf.position.x, tf.position.y}, goal_pos) <= 96.0F * 96.0F) {
                    goal_excited = true;
                    break;
                }
            }
        }

        auto draw_fences_for_side = [&](bool north_side) {
            for (const auto& seg : track_->goal_fences) {
                if ((seg.side < 0.0F) != north_side) {
                    continue;
                }
                const wope::Vec2 a = to_canvas(seg.start);
                const wope::Vec2 b = to_canvas(seg.end);
                if (!wope::components::is_visible_on_canvas(a, {0.0F, 0.0F}, kCanvasSize,
                                                            24.0F * kS) &&
                    !wope::components::is_visible_on_canvas(b, {0.0F, 0.0F}, kCanvasSize,
                                                            24.0F * kS)) {
                    continue;
                }
                // Ground shadow, lower rail, and bright top rail.
                renderer_.draw_line({a.x, a.y + kS}, {b.x, b.y + kS}, {20U, 24U, 28U, 255U});
                renderer_.draw_line(a, b, {122U, 132U, 146U, 255U});
                renderer_.draw_line({a.x, a.y - 2.0F * kS}, {b.x, b.y - 2.0F * kS},
                                    {212U, 220U, 230U, 255U});

                const wope::Vec2 mid{(a.x + b.x) * 0.5F, (a.y + b.y) * 0.5F};
                for (const wope::Vec2 p : {a, mid, b}) {
                    renderer_.draw_rect_filled({p.x - kS, p.y - 3.0F * kS, 2.0F * kS, 5.0F * kS},
                                               {54U, 60U, 70U, 255U});
                    renderer_.draw_rect_filled({p.x - kS, p.y - 3.0F * kS, kS, kS},
                                               {226U, 234U, 242U, 255U});
                }
            }
        };

        auto draw_spectators_for_side = [&](bool north_side) {
            for (const auto& sp : track_->goal_spectators) {
                if ((sp.side < 0.0F) != north_side) {
                    continue;
                }
                const wope::Vec2 cp = to_canvas(sp.pos);
                if (!wope::components::is_visible_on_canvas(cp, {0.0F, 0.0F}, kCanvasSize,
                                                            12.0F * kS)) {
                    continue;
                }
                const wope::f32 bob =
                    (goal_excited
                         ? ((std::sin(state.visual_clock * 11.0F + sp.phase) > 0.35F) ? -1.0F : 0.0F)
                         : ((std::sin(state.visual_clock * 2.8F + sp.phase) > 0.78F) ? -1.0F : 0.0F)) *
                    kS;
                const wope::f32 arm_y = (goal_excited ? -2.0F : -1.0F) * kS + bob;

                // Ground shadow & legs.
                renderer_.draw_rect_filled({cp.x - kS, cp.y + 3.0F * kS, 3.0F * kS, kS},
                                           {20U, 24U, 28U, 255U});
                renderer_.draw_rect_filled({cp.x - kS, cp.y + kS + bob, 3.0F * kS, 2.0F * kS},
                                           {34U, 38U, 48U, 255U});
                // Torso & arms.
                renderer_.draw_rect_filled({cp.x - kS, cp.y - kS + bob, 3.0F * kS, 2.0F * kS},
                                           sp.shirt_color);
                renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y + arm_y, kS, kS},
                                           sp.shirt_color);
                renderer_.draw_rect_filled({cp.x + 2.0F * kS, cp.y + arm_y, kS, kS},
                                           sp.shirt_color);
                // Head & hat/beanie.
                renderer_.draw_rect_filled({cp.x - kS, cp.y - 3.0F * kS + bob, 3.0F * kS, 2.0F * kS},
                                           sp.head_color);
                renderer_.draw_rect_filled({cp.x - kS, cp.y - 4.0F * kS + bob, 3.0F * kS, kS},
                                           sp.accent_color);
                if (sp.winter_gear != 0U) {
                    renderer_.draw_rect_filled({cp.x, cp.y - 5.0F * kS + bob, kS, kS},
                                               {244U, 250U, 255U, 255U});
                }
                // Optional waving spectator flag (or colorful umbrella in Rain).
                if (is_rain) {
                    const wope::f32 uy = cp.y - 6.0F * kS + bob;
                    renderer_.draw_rect_filled({cp.x - 2.0F * kS, uy + kS, 5.0F * kS, kS},
                                               sp.accent_color);
                    renderer_.draw_rect_filled({cp.x - kS, uy, 3.0F * kS, kS}, sp.shirt_color);
                    renderer_.draw_rect_filled({cp.x, uy - kS, kS, kS}, {228U, 236U, 244U, 255U});
                } else if (sp.has_flag) {
                    const wope::f32 wave = std::sin(
                        state.visual_clock * ((goal_excited ? 12.0F : 5.0F) * wp.wind_speed_mult) +
                        sp.phase);
                    const wope::f32 fx = cp.x + 3.0F * kS;
                    const wope::f32 fy = cp.y - 4.0F * kS + bob;
                    renderer_.draw_rect_filled({cp.x + 2.0F * kS, fy, kS, 4.0F * kS},
                                               {216U, 222U, 230U, 255U});
                    renderer_.draw_rect_filled(
                        {fx + (wave > 0.0F ? 0.0F : -kS), fy, 2.0F * kS, 2.0F * kS},
                        sp.accent_color);
                }
            }
        };

        // 3/4 depth order: north crowd -> north fence -> south fence -> south crowd.
        draw_spectators_for_side(true);
        draw_fences_for_side(true);
        draw_fences_for_side(false);
        draw_spectators_for_side(false);
    }

    // Wide charred scorch craters for destroyed Layer 0 cars.
    auto crater_view = registry.view<wope::components::TransformComponent, CarPhysicsComponent>();
    for (auto entity : crater_view) {
        const auto& phys = crater_view.get<CarPhysicsComponent>(entity);
        if (!phys.destroyed || phys.layer != kTrackLayerGround) {
            continue;
        }
        const auto& tf = crater_view.get<wope::components::TransformComponent>(entity);
        const wope::Vec2 cp = to_canvas({tf.position.x, tf.position.y});
        renderer_.draw_circle_filled(cp, 15 * static_cast<wope::i32>(kWorldArtScale),
                                     {38U, 34U, 32U, 255U});
        renderer_.draw_circle_filled(cp, 10 * static_cast<wope::i32>(kWorldArtScale),
                                     {20U, 18U, 18U, 255U});
        renderer_.draw_rect_filled({cp.x - 7.0F * kS, cp.y - 3.0F * kS, 14.0F * kS, 6.0F * kS},
                                   {54U, 48U, 46U, 255U});
        renderer_.draw_rect_filled({cp.x - 5.0F * kS, cp.y - 5.0F * kS, 3.0F * kS, 2.0F * kS},
                                   {28U, 26U, 28U, 255U});
        renderer_.draw_rect_filled({cp.x + 3.0F * kS, cp.y + 3.0F * kS, 4.0F * kS, 2.0F * kS},
                                   {32U, 28U, 28U, 255U});
        const bool ember_blink = (static_cast<wope::i32>(state.visual_clock * 10.0F) & 1) == 0;
        renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - kS, kS, kS},
                                   ember_blink ? wope::Color{255U, 146U, 28U, 255U}
                                               : wope::Color{216U, 56U, 22U, 255U});
        renderer_.draw_rect_filled({cp.x + 2.0F * kS, cp.y + kS, kS, kS},
                                   ember_blink ? wope::Color{216U, 56U, 22U, 255U}
                                               : wope::Color{255U, 186U, 44U, 255U});
    }
}

void TrackOverlayRenderSystem::draw_destructibles_for_layer(
    const RaceStateComponent& state, const wope::components::WorldCanvasFrame& frame,
    wope::u8 target_layer) {
    if (track_ == nullptr) {
        return;
    }
    constexpr wope::f32 kS = kWorldArtScaleF;
    constexpr wope::Vec2 kCanvasSize{static_cast<wope::f32>(kWorldCanvasWidth),
                                     static_cast<wope::f32>(kWorldCanvasHeight)};
    auto to_canvas = [&](wope::Vec2 world_pos) noexcept -> wope::Vec2 {
        return wope::components::snap_to_canvas_grid(world_pos * kS, frame.world_origin);
    };

    const bool is_ice_track = track_->palette.is_ice_track;
    const TrackTheme prop_theme = track_->palette.theme;
    for (wope::usize pi = 0U; pi < track_->destructibles.size(); ++pi) {
        const auto& prop = track_->destructibles[pi];
        if (prop.layer != target_layer) {
            continue;
        }
        const bool broken =
            (pi < state.destructibles_broken.size() && state.destructibles_broken[pi] != 0U);
        const wope::Vec2 cp = to_canvas(prop.pos);
        if (!wope::components::is_visible_on_canvas(cp, {0.0F, 0.0F}, kCanvasSize, 16.0F * kS)) {
            continue;
        }
        if (broken) {
            if (prop.kind == kDestructibleCone) {
                renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y, 2.0F * kS, 2.0F * kS},
                                           {255U, 128U, 24U, 255U});
                renderer_.draw_rect_filled({cp.x + kS, cp.y - 2.0F * kS, 2.0F * kS, kS},
                                           {242U, 244U, 246U, 255U});
                renderer_.draw_rect_filled({cp.x, cp.y + 2.0F * kS, kS, kS},
                                           {28U, 28U, 32U, 255U});
            } else if (prop.kind == kDestructibleBollard) {
                renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - kS, 3.0F * kS, 2.0F * kS},
                                           {224U, 46U, 38U, 255U});
                renderer_.draw_rect_filled({cp.x + kS, cp.y + kS, 3.0F * kS, kS},
                                           {242U, 244U, 246U, 255U});
            } else if (prop.kind == kDestructibleCrate) {
                renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - kS, 4.0F * kS, 2.0F * kS},
                                           {132U, 90U, 48U, 255U});
                renderer_.draw_rect_filled({cp.x + kS, cp.y + kS, 3.0F * kS, 2.0F * kS},
                                           {168U, 118U, 64U, 255U});
                renderer_.draw_rect_filled({cp.x - kS, cp.y + 3.0F * kS, kS, kS},
                                           {92U, 60U, 32U, 255U});
            } else if (prop.kind == kDestructibleTireStack) {
                renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 2.0F * kS, 4.0F * kS, 3.0F * kS},
                                           {26U, 28U, 34U, 255U});
                renderer_.draw_rect_filled({cp.x + kS, cp.y, 4.0F * kS, 3.0F * kS},
                                           {44U, 48U, 56U, 255U});
                renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y + 2.0F * kS, 2.0F * kS, kS},
                                           {226U, 46U, 38U, 255U});
            } else if (prop.kind == kDestructibleSponsorBoard) {
                renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - kS, 4.0F * kS, 2.0F * kS},
                                           {248U, 206U, 42U, 255U});
                renderer_.draw_rect_filled({cp.x + kS, cp.y + kS, 4.0F * kS, 2.0F * kS},
                                           {226U, 42U, 36U, 255U});
                renderer_.draw_rect_filled({cp.x - kS, cp.y - 3.0F * kS, 2.0F * kS, kS},
                                           {242U, 244U, 248U, 255U});
            } else if (prop.kind == kDestructibleFuelDrum) {
                renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 3.0F * kS, 9.0F * kS, 7.0F * kS},
                                           {26U, 24U, 28U, 255U});
                renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - kS, 3.0F * kS, 2.0F * kS},
                                           {194U, 38U, 32U, 255U});
                renderer_.draw_rect_filled({cp.x + kS, cp.y, 2.0F * kS, 2.0F * kS},
                                           {252U, 138U, 32U, 255U});
                renderer_.draw_rect_filled({cp.x - kS, cp.y + 2.0F * kS, kS, kS},
                                           {248U, 214U, 64U, 255U});
            } else if (is_ice_track) {
                renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - kS, 2.0F * kS, 2.0F * kS},
                                           {244U, 250U, 255U, 255U});
                renderer_.draw_rect_filled({cp.x + kS, cp.y + kS, 3.0F * kS, kS},
                                           {142U, 202U, 240U, 255U});
                renderer_.draw_rect_filled({cp.x, cp.y - 2.0F * kS, kS, kS},
                                           {210U, 232U, 248U, 255U});
                renderer_.draw_rect_filled({cp.x + 3.0F * kS, cp.y - kS, kS, kS},
                                           {244U, 250U, 255U, 255U});
            } else if (prop_theme == TrackTheme::Volcano) {
                renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - kS, 2.0F * kS, 2.0F * kS},
                                           {62U, 46U, 46U, 255U});
                renderer_.draw_rect_filled({cp.x + kS, cp.y + kS, 2.0F * kS, kS},
                                           {252U, 128U, 28U, 255U});
            } else if (prop_theme == TrackTheme::Galaxy) {
                renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - kS, 2.0F * kS, 2.0F * kS},
                                           {216U, 92U, 255U, 255U});
                renderer_.draw_rect_filled({cp.x + kS, cp.y + kS, 2.0F * kS, kS},
                                           {68U, 232U, 255U, 255U});
            } else {
                renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - kS, kS, kS},
                                           {246U, 224U, 68U, 255U});
                renderer_.draw_rect_filled({cp.x + 2.0F * kS, cp.y - 2.0F * kS, kS, kS},
                                           {236U, 98U, 146U, 255U});
                renderer_.draw_rect_filled({cp.x, cp.y + 2.0F * kS, kS, kS},
                                           {84U, 148U, 64U, 255U});
                renderer_.draw_rect_filled({cp.x + 3.0F * kS, cp.y + kS, kS, kS},
                                           {248U, 248U, 250U, 255U});
            }
            continue;
        }
        if (prop.kind == kDestructibleCone) {
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - kS, 5.0F * kS, 4.0F * kS},
                                       {30U, 30U, 34U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - 2.0F * kS, 3.0F * kS, 4.0F * kS},
                                       {255U, 122U, 22U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - kS, 3.0F * kS, kS},
                                       {246U, 248U, 250U, 255U});
            renderer_.draw_rect_filled({cp.x, cp.y - 3.0F * kS, kS, kS}, {255U, 138U, 28U, 255U});
        } else if (prop.kind == kDestructibleBollard) {
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - 3.0F * kS, 5.0F * kS, 6.0F * kS},
                                       {24U, 26U, 30U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - 3.0F * kS, 3.0F * kS, 5.0F * kS},
                                       {226U, 42U, 34U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - kS, 3.0F * kS, 2.0F * kS},
                                       {246U, 248U, 250U, 255U});
        } else if (prop.kind == kDestructibleCrate) {
            renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 3.0F * kS, 9.0F * kS, 8.0F * kS},
                                       {36U, 26U, 18U, 255U});
            renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - 2.0F * kS, 7.0F * kS, 6.0F * kS},
                                       {168U, 118U, 64U, 255U});
            renderer_.draw_line({cp.x - 3.0F * kS, cp.y - 2.0F * kS},
                                {cp.x + 3.0F * kS, cp.y + 3.0F * kS}, {112U, 74U, 36U, 255U});
            renderer_.draw_line({cp.x - 3.0F * kS, cp.y + 3.0F * kS},
                                {cp.x + 3.0F * kS, cp.y - 2.0F * kS}, {112U, 74U, 36U, 255U});
        } else if (prop.kind == kDestructibleTireStack) {
            renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 3.0F * kS, 8.0F * kS, 7.0F * kS},
                                       {20U, 22U, 26U, 255U});
            renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - 3.0F * kS, 6.0F * kS, 5.0F * kS},
                                       {42U, 46U, 54U, 255U});
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - 2.0F * kS, 4.0F * kS, 3.0F * kS},
                                       {226U, 44U, 38U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - kS, 2.0F * kS, 2.0F * kS},
                                       {18U, 20U, 24U, 255U});
        } else if (prop.kind == kDestructibleSponsorBoard) {
            renderer_.draw_rect_filled({cp.x - 5.0F * kS, cp.y - 2.0F * kS, 10.0F * kS, 5.0F * kS},
                                       {28U, 32U, 38U, 255U});
            renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 2.0F * kS, 8.0F * kS, 3.0F * kS},
                                       {248U, 206U, 42U, 255U});
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - 2.0F * kS, 2.0F * kS, 3.0F * kS},
                                       {226U, 42U, 36U, 255U});
            renderer_.draw_rect_filled({cp.x + kS, cp.y - 2.0F * kS, 2.0F * kS, 3.0F * kS},
                                       {244U, 246U, 250U, 255U});
        } else if (prop.kind == kDestructibleFuelDrum) {
            renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - 4.0F * kS, 6.0F * kS, 8.0F * kS},
                                       {30U, 24U, 26U, 255U});
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - 3.0F * kS, 5.0F * kS, 6.0F * kS},
                                       {222U, 38U, 32U, 255U});
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - kS, 5.0F * kS, 2.0F * kS},
                                       {250U, 212U, 48U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - 3.0F * kS, 3.0F * kS, kS},
                                       {192U, 198U, 210U, 255U});
        } else if (is_ice_track) {
            renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 2.0F * kS, 8.0F * kS, 5.0F * kS},
                                       {210U, 232U, 248U, 255U});
            renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - 3.0F * kS, 6.0F * kS, 4.0F * kS},
                                       {244U, 250U, 255U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - 2.0F * kS, 2.0F * kS, 3.0F * kS},
                                       {142U, 202U, 240U, 255U});
            renderer_.draw_rect_filled({cp.x + 2.0F * kS, cp.y - kS, kS, kS},
                                       {142U, 202U, 240U, 255U});
        } else if (prop_theme == TrackTheme::Volcano) {
            renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 3.0F * kS, 8.0F * kS, 6.0F * kS},
                                       {46U, 36U, 38U, 255U});
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - kS, 4.0F * kS, 2.0F * kS},
                                       {252U, 118U, 28U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - kS, 2.0F * kS, kS},
                                       {255U, 224U, 72U, 255U});
        } else if (prop_theme == TrackTheme::Galaxy) {
            renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - 2.0F * kS, 6.0F * kS, 5.0F * kS},
                                       {126U, 52U, 212U, 255U});
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - 3.0F * kS, 4.0F * kS, 6.0F * kS},
                                       {216U, 96U, 255U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - kS, 2.0F * kS, 2.0F * kS},
                                       {98U, 238U, 255U, 255U});
        } else if (prop_theme == TrackTheme::Clouds) {
            renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 2.0F * kS, 8.0F * kS, 5.0F * kS},
                                       {216U, 228U, 248U, 255U});
            renderer_.draw_rect_filled({cp.x - 3.0F * kS, cp.y - 3.0F * kS, 6.0F * kS, 4.0F * kS},
                                       {254U, 254U, 255U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - kS, 2.0F * kS, 2.0F * kS},
                                       {252U, 212U, 64U, 255U});
        } else if (prop_theme == TrackTheme::Beach || prop_theme == TrackTheme::Islands) {
            renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 2.0F * kS, 8.0F * kS, 5.0F * kS},
                                       {222U, 194U, 132U, 255U});
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - kS, 3.0F * kS, kS},
                                       {246U, 98U, 72U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y - 2.0F * kS, kS, 3.0F * kS},
                                       {246U, 98U, 72U, 255U});
            renderer_.draw_rect_filled({cp.x + 2.0F * kS, cp.y, 2.0F * kS, 2.0F * kS},
                                       {250U, 246U, 236U, 255U});
        } else if (prop_theme == TrackTheme::Desert) {
            renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 2.0F * kS, 8.0F * kS, 5.0F * kS},
                                       {188U, 146U, 88U, 255U});
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - 3.0F * kS, 4.0F * kS, 5.0F * kS},
                                       {64U, 152U, 72U, 255U});
            renderer_.draw_rect_filled({cp.x, cp.y - 3.0F * kS, kS, kS}, {248U, 186U, 52U, 255U});
        } else {
            renderer_.draw_rect_filled({cp.x - 4.0F * kS, cp.y - 3.0F * kS, 8.0F * kS, 6.0F * kS},
                                       {52U, 128U, 48U, 255U});
            renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - kS, kS, kS},
                                       {246U, 224U, 68U, 255U});
            renderer_.draw_rect_filled({cp.x + kS, cp.y - 2.0F * kS, kS, kS},
                                       {236U, 98U, 146U, 255U});
            renderer_.draw_rect_filled({cp.x + 2.0F * kS, cp.y + kS, kS, kS},
                                       {248U, 248U, 250U, 255U});
            renderer_.draw_rect_filled({cp.x - kS, cp.y + kS, kS, kS}, {246U, 224U, 68U, 255U});
        }
    }
}

void TrackOverlayRenderSystem::draw_car_explosions_for_layer(
    entt::registry& registry, const wope::components::WorldCanvasFrame& frame,
    wope::u8 target_layer) {
    constexpr wope::f32 kS = kWorldArtScaleF;
    auto to_canvas = [&](wope::Vec2 world_pos) noexcept -> wope::Vec2 {
        return wope::components::snap_to_canvas_grid(world_pos * kS, frame.world_origin);
    };

    auto car_view = registry.view<wope::components::TransformComponent, CarPhysicsComponent>();
    for (auto entity : car_view) {
        const auto& phys = car_view.get<CarPhysicsComponent>(entity);
        if (!phys.destroyed || phys.explosion_timer <= 0.0F || phys.layer != target_layer) {
            continue;
        }
        const auto& tf = car_view.get<wope::components::TransformComponent>(entity);
        const wope::Vec2 cp = to_canvas({tf.position.x, tf.position.y});
        const wope::f32 t =
            1.0F - std::clamp(phys.explosion_timer / kExplosionDuration, 0.0F, 1.0F);
        const wope::f32 ease_out = 1.0F - (1.0F - t) * (1.0F - t);

        // 1) Twin expanding shockwave rings.
        if (t < 0.62F) {
            const wope::f32 st = t / 0.62F;
            const wope::i32 shock_r = static_cast<wope::i32>((6.0F + st * 50.0F) * kS);
            const wope::Color shock_col = st < 0.35F ? wope::Color{255U, 250U, 210U, 255U}
                                                     : wope::Color{255U, 168U, 56U, 255U};
            renderer_.draw_circle_outline(cp, shock_r, shock_col);
            renderer_.draw_circle_outline(cp, shock_r + 1, shock_col);
        }
        if (t > 0.08F && t < 0.78F) {
            const wope::f32 st2 = (t - 0.08F) / 0.70F;
            const wope::i32 shock_r2 = static_cast<wope::i32>((5.0F + st2 * 38.0F) * kS);
            renderer_.draw_circle_outline(cp, shock_r2, {226U, 58U, 24U, 255U});
        }

        // 2) Sharp radial blast speed-lines during initial detonation.
        if (t < 0.24F) {
            const wope::f32 rt = t / 0.24F;
            const wope::f32 r_in = (8.0F + rt * 18.0F) * kS;
            const wope::f32 r_out = r_in + (12.0F + (1.0F - rt) * 14.0F) * kS;
            const wope::Color ray_col = rt < 0.5F ? wope::Color{255U, 252U, 216U, 255U}
                                                  : wope::Color{255U, 196U, 64U, 255U};
            wope::fx::draw_radial_burst(renderer_, cp, r_in, r_out, 12U, 0.17F, ray_col);
        }

        // 3) Massive multi-lobe billowing fireball.
        if (t < 0.80F) {
            const wope::f32 ft = t / 0.80F;
            const wope::f32 swell =
                ft < 0.35F ? (0.45F + (ft / 0.35F) * 0.55F)
                           : std::max(0.0F, 1.0F - ((ft - 0.35F) / 0.65F) * 0.72F);
            const wope::i32 main_r = std::max(2, static_cast<wope::i32>(26.0F * swell * kS));
            const wope::f32 lobe_spread = (7.0F + ease_out * 14.0F) * kS;
            const wope::fx::FireballColors colors{
                .smoke_rim = {46U, 42U, 44U, 255U},
                .outer = {212U, 38U, 20U, 255U},
                .mid = {255U, 122U, 22U, 255U},
                .inner = {255U, 224U, 64U, 255U},
                .core = {255U, 252U, 214U, 255U},
            };
            wope::fx::draw_multi_lobe_fireball(renderer_, cp, main_r, lobe_spread, t * 1.4F, ft,
                                               colors);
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
            const wope::Vec2 sc = cp + sb.offset * kS;
            const wope::i32 sr = std::max(2, static_cast<wope::i32>(sb.max_r * env * kS));
            renderer_.draw_circle_filled(sc, sr, {226U, 46U, 20U, 255U});
            renderer_.draw_circle_filled(sc, std::max(1, sr - 4), {255U, 138U, 24U, 255U});
            if (st < 0.55F) {
                renderer_.draw_circle_filled(sc, std::max(1, sr - 8), {255U, 246U, 152U, 255U});
            }
            renderer_.draw_circle_outline(
                sc, static_cast<wope::i32>(static_cast<wope::f32>(sr) + (3.0F + st * 8.0F) * kS),
                {255U, 206U, 72U, 255U});
        }
    }
}

void TrackOverlayRenderSystem::render_underpass_fx(
    entt::registry& registry, const wope::components::WorldCanvasFrame& frame) {
    if (track_ == nullptr || state_entity_ == entt::null || !registry.valid(state_entity_)) {
        return;
    }
    constexpr wope::f32 kS = kWorldArtScaleF;
    constexpr wope::Vec2 kCanvasSize{static_cast<wope::f32>(kWorldCanvasWidth),
                                     static_cast<wope::f32>(kWorldCanvasHeight)};
    const auto& state = registry.get<RaceStateComponent>(state_entity_);
    // Layer 0 transient dust, sparks, rain spray, smoke, and explosions (occluded under overpass decks).
    state.fx_particles.render_layer(kTrackLayerGround, renderer_, frame.world_origin, kCanvasSize,
                                    kS);
    draw_car_explosions_for_layer(registry, frame, kTrackLayerGround);
}

void TrackOverlayRenderSystem::render_overpass_deck(
    entt::registry& registry, const wope::components::WorldCanvasFrame& frame) {
    if (track_ == nullptr || !track_->has_overpass || state_entity_ == entt::null ||
        !registry.valid(state_entity_)) {
        return;
    }

    constexpr wope::f32 kS = kWorldArtScaleF;
    constexpr wope::Vec2 kCanvasSize{static_cast<wope::f32>(kWorldCanvasWidth),
                                     static_cast<wope::f32>(kWorldCanvasHeight)};
    auto to_canvas = [&](wope::Vec2 world_pos) noexcept -> wope::Vec2 {
        return wope::components::snap_to_canvas_grid(world_pos * kS, frame.world_origin);
    };

    const auto& state = registry.get<RaceStateComponent>(state_entity_);
    const bool is_sunny = (state.weather == WeatherType::Sunshine);
    const bool is_rain = (state.weather == WeatherType::Rain);

    // Animated rain splashes or sunlit heat shimmer on top of the elevated overpass deck.
    if (is_rain || is_sunny) {
        constexpr wope::i32 kTile = 16;
        constexpr wope::f32 kTilePx = static_cast<wope::f32>(kTile) * kS;
        const wope::i32 min_tx = std::max(
            0, static_cast<wope::i32>(std::floor((frame.world_origin.x - kTilePx) / kTilePx)));
        const wope::i32 max_tx = std::min(
            static_cast<wope::i32>(kTrackWidth / 16U) - 1,
            static_cast<wope::i32>(
                std::ceil((frame.world_origin.x + frame.canvas_src.w + kTilePx) / kTilePx)));
        const wope::i32 min_ty = std::max(
            0, static_cast<wope::i32>(std::floor((frame.world_origin.y - kTilePx) / kTilePx)));
        const wope::i32 max_ty = std::min(
            static_cast<wope::i32>(kTrackHeight / 16U) - 1,
            static_cast<wope::i32>(
                std::ceil((frame.world_origin.y + frame.canvas_src.h + kTilePx) / kTilePx)));

        for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
            for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
                const wope::f32 wx = static_cast<wope::f32>(tx * kTile) + 8.0F;
                const wope::f32 wy = static_cast<wope::f32>(ty * kTile) + 8.0F;
                const TrackQueryResult q = track_->sample_at({wx, wy}, kTrackLayerOverpass);
                if (q.layer != kTrackLayerOverpass || q.elevation < 0.48F ||
                    (q.surface != SurfaceType::Asphalt && q.surface != SurfaceType::Ice)) {
                    continue;
                }
                const wope::u32 h =
                    wope::hash_2d(static_cast<wope::u32>(tx) + 17U, static_cast<wope::u32>(ty) + 31U);
                if (is_rain && (h & 3U) == 0U) {
                    const wope::f32 phase =
                        std::fmod(state.visual_clock * 3.4F + static_cast<wope::f32>(h & 31U) * 0.21F,
                                  1.0F);
                    if (phase < 0.42F) {
                        const wope::f32 ox = static_cast<wope::f32>((h >> 5U) % 12U) + 2.0F;
                        const wope::f32 oy = static_cast<wope::f32>((h >> 9U) % 12U) + 2.0F;
                        const wope::Vec2 cp = to_canvas(
                            {static_cast<wope::f32>(tx * kTile) + ox,
                             static_cast<wope::f32>(ty * kTile) + oy});
                        const wope::Color splash_col =
                            phase < 0.18F ? wope::Color{202U, 234U, 255U, 255U}
                                          : wope::Color{126U, 174U, 214U, 255U};
                        if (phase < 0.14F) {
                            renderer_.draw_point(cp, splash_col);
                        } else if (phase < 0.28F) {
                            renderer_.draw_circle_outline(cp, 2, splash_col);
                        } else {
                            renderer_.draw_circle_outline(cp, 3, splash_col);
                        }
                    }
                } else if (is_sunny && (h & 15U) == 0U) {
                    const wope::f32 shimmer = std::sin(
                        state.visual_clock * 3.2F + static_cast<wope::f32>(tx * 5 + ty * 3) * 0.45F);
                    if (shimmer > 0.80F) {
                        const wope::f32 ox = static_cast<wope::f32>((h >> 4U) % 10U) + 2.0F;
                        const wope::f32 oy = static_cast<wope::f32>((h >> 8U) % 10U) + 2.0F;
                        const wope::Vec2 cp = to_canvas(
                            {static_cast<wope::f32>(tx * kTile) + ox,
                             static_cast<wope::f32>(ty * kTile) + oy});
                        renderer_.draw_rect_filled({cp.x, cp.y, 3.0F, 1.0F},
                                                   {250U, 232U, 152U, 255U});
                    }
                }
            }
        }
    }

    // Permanent tire marks deposited on top of the overpass bridge deck.
    state.skids.render_layer(kTrackLayerOverpass, renderer_, frame.world_origin, kCanvasSize, kS);

    // Layer 1 overpass destructible props.
    draw_destructibles_for_layer(state, frame, kTrackLayerOverpass);

    // Charred scorch craters for destroyed Layer 1 cars on the overpass.
    auto crater_view = registry.view<wope::components::TransformComponent, CarPhysicsComponent>();
    for (auto entity : crater_view) {
        const auto& phys = crater_view.get<CarPhysicsComponent>(entity);
        if (!phys.destroyed || phys.layer != kTrackLayerOverpass) {
            continue;
        }
        const auto& tf = crater_view.get<wope::components::TransformComponent>(entity);
        const wope::Vec2 cp = to_canvas({tf.position.x, tf.position.y});
        renderer_.draw_circle_filled(cp, 15 * static_cast<wope::i32>(kWorldArtScale),
                                     {38U, 34U, 32U, 255U});
        renderer_.draw_circle_filled(cp, 10 * static_cast<wope::i32>(kWorldArtScale),
                                     {20U, 18U, 18U, 255U});
        renderer_.draw_rect_filled({cp.x - 7.0F * kS, cp.y - 3.0F * kS, 14.0F * kS, 6.0F * kS},
                                   {54U, 48U, 46U, 255U});
        const bool ember_blink = (static_cast<wope::i32>(state.visual_clock * 10.0F) & 1) == 0;
        renderer_.draw_rect_filled({cp.x - 2.0F * kS, cp.y - kS, kS, kS},
                                   ember_blink ? wope::Color{255U, 146U, 28U, 255U}
                                               : wope::Color{216U, 56U, 22U, 255U});
        renderer_.draw_rect_filled({cp.x + 2.0F * kS, cp.y + kS, kS, kS},
                                   ember_blink ? wope::Color{216U, 56U, 22U, 255U}
                                               : wope::Color{255U, 186U, 44U, 255U});
    }
}

void TrackOverlayRenderSystem::update(entt::registry& registry, [[maybe_unused]] wope::f32 dt) {
    if (track_ == nullptr || state_entity_ == entt::null || !registry.valid(state_entity_)) {
        return;
    }

    constexpr wope::f32 kS = kWorldArtScaleF;
    const auto& state = registry.get<RaceStateComponent>(state_entity_);
    const auto cam = wope::components::resolve_primary_camera(registry);
    const auto frame = wope::components::compute_world_canvas_frame(
        cam.position * kS, viewport_size_ * kS, cam.zoom);
    constexpr wope::Vec2 kCanvasSize{static_cast<wope::f32>(kWorldCanvasWidth),
                                     static_cast<wope::f32>(kWorldCanvasHeight)};
    auto to_canvas = [&](wope::Vec2 world_pos) noexcept -> wope::Vec2 {
        return wope::components::snap_to_canvas_grid(world_pos * kS, frame.world_origin);
    };

    // Layer 1 overpass transient dust, sparks, smoke, and explosion debris (viewport-culled).
    state.fx_particles.render_layer(kTrackLayerOverpass, renderer_, frame.world_origin, kCanvasSize,
                                    kS);

    // Overhead start/finish gantry arch so cars visibly pass beneath it.
    if (!track_->samples.empty()) {
        const SplineSample s0 = track_->sample_at_distance(0.0F);
        const wope::f32 half = track_->road_half_width + 7.0F;
        const wope::Vec2 p_l = s0.pos - s0.normal * half;
        const wope::Vec2 p_r = s0.pos + s0.normal * half;
        const wope::Vec2 cl = to_canvas(p_l);
        const wope::Vec2 cr = to_canvas(p_r);
        const TrackTheme g_theme = track_->palette.theme;
        const wope::Color gantry_accent =
            (g_theme == TrackTheme::Galaxy)
                ? wope::Color{72U, 232U, 255U, 255U}
                : (g_theme == TrackTheme::Clouds
                       ? wope::Color{250U, 206U, 58U, 255U}
                       : (g_theme == TrackTheme::Volcano
                              ? wope::Color{252U, 112U, 28U, 255U}
                              : (g_theme == TrackTheme::Beach || g_theme == TrackTheme::Islands
                                     ? wope::Color{44U, 198U, 206U, 255U}
                                     : wope::Color{225U, 28U, 32U, 255U})));
        renderer_.draw_line(cl, cr, {36U, 40U, 48U, 255U});
        renderer_.draw_line({cl.x, cl.y - 1.0F}, {cr.x, cr.y - 1.0F}, {36U, 40U, 48U, 255U});
        renderer_.draw_line({cl.x, cl.y - 2.0F}, {cr.x, cr.y - 2.0F}, gantry_accent);
        renderer_.draw_line({cl.x, cl.y + 1.0F}, {cr.x, cr.y + 1.0F}, {238U, 240U, 244U, 255U});
        // Support pillars.
        renderer_.draw_rect_filled({cl.x - 2.0F * kS, cl.y - 2.0F * kS, 5.0F * kS, 5.0F * kS},
                                   {22U, 24U, 30U, 255U});
        renderer_.draw_rect_filled({cr.x - 2.0F * kS, cr.y - 2.0F * kS, 5.0F * kS, 5.0F * kS},
                                   {22U, 24U, 30U, 255U});
    }

    // Expanding explosion fireballs for Layer 1 overpass cars (Layer 0 draws in render_underpass_fx).
    draw_car_explosions_for_layer(registry, frame, kTrackLayerOverpass);

    // Crisp player indicator chevron, remote P# tag, and debug labels (always visible above bridges).
    const auto& roster = get_driver_roster();
    auto car_view = registry.view<wope::components::TransformComponent, CarIdentityComponent,
                                  CarPhysicsComponent>();
    for (auto entity : car_view) {
        const auto& tf = car_view.get<wope::components::TransformComponent>(entity);
        const auto& id = car_view.get<CarIdentityComponent>(entity);
        const auto& phys = car_view.get<CarPhysicsComponent>(entity);
        const wope::Vec2 cp = to_canvas({tf.position.x, tf.position.y});

        if (id.is_player) {
            const wope::Color marker =
                phys.destroyed ? wope::Color{240U, 64U, 52U, 255U}
                               : wope::Color{250U, 214U, 48U, 255U};
            renderer_.draw_rect_filled({cp.x - 3.0F, cp.y - 26.0F, 7.0F, 3.0F}, marker);
            renderer_.draw_rect_filled({cp.x - 1.0F, cp.y - 23.0F, 3.0F, 2.0F}, marker);
            renderer_.draw_point({cp.x, cp.y - 21.0F}, marker);
            renderer_.draw_rect_filled({cp.x - 3.0F, cp.y - 27.0F, 7.0F, 1.0F},
                                       {18U, 20U, 24U, 255U});
        } else if (id.is_human) {
            char tag[8]{};
            std::snprintf(tag, sizeof(tag), "P%u", id.car_index + 1U);
            renderer_.draw_rect_filled({cp.x - 6.0F, cp.y - 31.0F, 13.0F, 9.0F},
                                       {14U, 18U, 24U, 255U});
            wope::draw_pixel_text(renderer_, {cp.x - 4.0F, cp.y - 29.0F}, tag,
                                  {72U, 224U, 248U, 255U}, 1);
        } else if (state.show_debug) {
            wope::draw_pixel_text(renderer_, {cp.x - 7.0F, cp.y - 30.0F}, roster[id.car_index].code,
                                  {242U, 244U, 248U, 255U}, 1);
        }

        if (state.show_debug) {
            renderer_.draw_circle_outline(cp,
                                          static_cast<wope::i32>(std::lround(phys.collision_radius * kS)),
                                          {64U, 255U, 128U, 255U});
            if (const auto* ai = registry.try_get<AIControllerComponent>(entity);
                ai != nullptr && (!(id.is_human || id.is_player) || ai->autopilot_enabled)) {
                const wope::Vec2 lt = to_canvas(ai->lookahead_target);
                renderer_.draw_line(cp, lt, {255U, 224U, 64U, 255U});
                renderer_.draw_rect_filled({lt.x - 2.0F, lt.y - 2.0F, 5.0F, 5.0F},
                                           {255U, 80U, 80U, 255U});
            }
        }
    }

    // Small ambient birds: winged birds soaring overhead (perched birds draw in render_ground).
    for (const auto& bird : state.birds) {
        if (bird.state != BirdState::Flying) {
            continue;
        }
        const wope::Vec2 ground = to_canvas(bird.pos);
        if (!wope::components::is_visible_on_canvas(ground, {0.0F, 0.0F}, kCanvasSize, 24.0F * kS)) {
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

        const wope::Vec2 bp = to_canvas({bird.pos.x, bird.pos.y - bird.altitude});
        const wope::Vec2 sh = to_canvas(
            {bird.pos.x + bird.altitude * 0.45F, bird.pos.y + bird.altitude * 0.40F});
        renderer_.draw_rect_filled({sh.x - kS, sh.y, 2.0F * kS, kS}, {20U, 24U, 22U, 255U});

        const wope::f32 wsin = std::sin(bird.flap_phase);
        const wope::f32 wy = (wsin > 0.35F) ? -2.0F : ((wsin < -0.35F) ? 2.0F : 0.0F);
        renderer_.draw_rect_filled({bp.x - 1.0F, bp.y - 1.0F, 2.0F, 2.0F}, body);
        renderer_.draw_line({bp.x - 1.0F, bp.y}, {bp.x - 4.0F, bp.y + wy}, wing);
        renderer_.draw_line({bp.x + 1.0F, bp.y}, {bp.x + 4.0F, bp.y + wy}, wing);
    }

    // World-space overhead weather atmosphere (100% cutout-safe pixel art & dithering).
    if (state.weather == WeatherType::Rain) {
        wope::fx::draw_parallax_rain(renderer_, frame.world_origin, kCanvasSize, state.visual_clock,
                                     wope::fx::ParallaxRainConfig{.pixels_per_unit = kS});
    } else if (state.weather == WeatherType::Cloudy) {
        wope::fx::draw_drifting_cloud_shadows(
            renderer_, cloud_shadow_tex_, frame.world_origin, kCanvasSize, state.visual_clock,
            wope::fx::CloudShadowLayerConfig{
                .cloud_count = 5U,
                .world_size = {static_cast<wope::f32>(kTrackWidth),
                               static_cast<wope::f32>(kTrackHeight)},
                .texture_size = {static_cast<wope::f32>(kCloudShadowWidth),
                                 static_cast<wope::f32>(kCloudShadowHeight)},
                .pixels_per_unit = kS,
            });
        wope::fx::draw_parallax_wind_gusts(renderer_, frame.world_origin, kCanvasSize,
                                           state.visual_clock,
                                           wope::fx::WindGustConfig{.pixels_per_unit = kS});
    } else {
        wope::fx::draw_parallax_motes(renderer_, frame.world_origin, kCanvasSize,
                                      state.visual_clock,
                                      wope::fx::AmbientMotesConfig{.pixels_per_unit = kS});
    }

    // Biome-specific overhead atmosphere (rising volcanic embers, cosmic shooting stars).
    if (track_->palette.theme == TrackTheme::Volcano) {
        wope::fx::draw_parallax_motes(
            renderer_, frame.world_origin, kCanvasSize, state.visual_clock,
            wope::fx::AmbientMotesConfig{
                .count = 28U,
                .hash_salt_y = 3137U,
                .hash_seed = 13U,
                .pixels_per_unit = kS,
                .parallax = 0.85F,
                .drift_vel = {0.0F, -24.0F},
                .vertical_speed_spread = -18.0F,
                .sway_amp = {12.0F, 0.0F},
                .sway_freq = {2.1F, 0.0F},
                .pixel_size = 2.0F,
                .primary_color = {255U, 118U, 32U, 255U},
                .highlight_color = {255U, 232U, 88U, 255U},
                .use_twinkle = false,
                .highlight_stride = 3U,
            });
    } else if (track_->palette.theme == TrackTheme::Galaxy) {
        wope::fx::draw_shooting_stars(renderer_, kCanvasSize, state.visual_clock, 4U, kS);
    }

    if (state.show_debug) {
        const wope::usize n = track_->samples.size();
        for (wope::usize i = 0U; i < n; i += 2U) {
            const auto& sa = track_->samples[i];
            const auto& sb = track_->samples[(i + 2U) % n];
            const wope::Vec2 a = to_canvas(sa.pos);
            const wope::Vec2 b = to_canvas(sb.pos);
            const wope::Color col =
                (sa.layer == kTrackLayerOverpass || sb.layer == kTrackLayerOverpass)
                    ? wope::Color{255U, 212U, 56U, 255U}
                    : wope::Color{255U, 255U, 255U, 255U};
            renderer_.draw_line(a, b, col);
        }
    }
}

}  // namespace f1_racer
