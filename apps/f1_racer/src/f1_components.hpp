#pragma once

#include <array>
#include <string>
#include <vector>

#include "f1_tracks.hpp"
#include "f1_types.hpp"
#include "wope/core/rng.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/effects.hpp"
#include "wope/renderer/render_types.hpp"

namespace f1_racer {

inline constexpr wope::usize kMaxSkids = 4096U;
inline constexpr wope::usize kMaxFxParticles = 320U;

struct CarIdentityComponent {
    wope::u32 car_index{0U};
    wope::u32 livery_index{0U};
    bool is_player{false};
    bool is_human{false};
};

struct CarInputComponent {
    wope::f32 throttle{0.0F};
    wope::f32 brake{0.0F};
    wope::f32 steer{0.0F};
    bool ers{false};
};

struct CarPhysicsComponent {
    wope::f32 heading{0.0F};
    wope::Vec2 velocity{0.0F, 0.0F};
    wope::f32 forward_speed{0.0F};
    wope::f32 lateral_speed{0.0F};
    wope::f32 ers_energy{1.0F};
    bool ers_active{false};
    wope::f32 slipstream_factor{0.0F};
    wope::f32 collision_radius{6.0F};
    SurfaceType surface{SurfaceType::Asphalt};
    bool drifting{false};
    bool wrong_way{false};
    wope::f32 hit_cooldown{0.0F};
    wope::f32 kerb_sfx_cooldown{0.0F};
    wope::f32 ers_sfx_cooldown{0.0F};
    wope::f32 wet_spray_sfx_cooldown{0.0F};
    wope::f32 max_health{100.0F};
    wope::f32 health{100.0F};
    bool destroyed{false};
    wope::f32 explosion_timer{0.0F};
    wope::u8 layer{0U};
};

struct AIControllerComponent {
    wope::f32 pace{0.95F};
    wope::f32 aggression{0.6F};
    wope::f32 preferred_lane{0.0F};
    wope::f32 lap_pace_variance{1.0F};
    wope::f32 current_lane_offset{0.0F};
    wope::Vec2 lookahead_target{0.0F, 0.0F};
    wope::f32 stuck_timer{0.0F};
    wope::f32 recovery_timer{0.0F};
    wope::f32 recovery_steer{1.0F};
    bool autopilot_enabled{false};
};

struct RacerTimingComponent {
    wope::u32 laps_completed{0U};
    wope::u8 next_sector{1U};
    wope::f32 prev_spline_s{0.0F};
    wope::f32 curr_spline_s{0.0F};
    wope::f32 current_lap_time{0.0F};
    wope::f32 total_race_time{0.0F};
    wope::f32 best_lap_time{0.0F};
    wope::f32 finish_time{0.0F};
    wope::f32 race_progress{0.0F};
    wope::u32 position{1U};
    bool finished{false};
    bool dnf{false};
    std::vector<wope::f32> lap_times{};
};

enum class BirdState : wope::u8 {
    Perched = 0,
    Flying = 1
};

struct AmbientBird {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::Vec2 vel{0.0F, 0.0F};
    wope::f32 flap_phase{0.0F};
    wope::f32 altitude{0.0F};
    wope::f32 peck_timer{0.0F};
    BirdState state{BirdState::Perched};
    bool crossing{false};
    wope::u8 tint{0U};
};

struct RaceStateComponent {
    CircuitId circuit_id{CircuitId::Monza};
    WeatherType weather{WeatherType::Sunshine};
    RacePhase phase{RacePhase::CircuitSelect};
    ResultsTab results_tab{ResultsTab::Leaderboard};
    wope::u32 total_laps{kTotalLaps};
    wope::f32 race_clock{0.0F};
    wope::f32 visual_clock{0.0F};
    wope::f32 countdown_timer{0.0F};
    wope::u32 lights_lit{0U};
    wope::f32 checkered_timer{0.0F};
    wope::f32 overall_best_lap{0.0F};
    wope::u32 overall_best_car{kCarCount};
    wope::u32 overall_best_lap_num{0U};
    bool is_multiplayer{false};
    wope::u32 human_count{1U};
    wope::u32 local_car_index{kPlayerStartSlot};
    wope::f32 mp_finish_timer{0.0F};
    bool mp_finish_active{false};
    bool suppress_side_effects{false};
    std::string player_banner_text{};
    wope::f32 player_banner_timer{0.0F};
    wope::Color player_banner_color{};
    bool show_minimap{true};
    bool show_lap_feed{true};
    bool show_debug{false};
    bool muted{false};
    wope::i32 log_scroll{0};
    bool results_logged{false};
    std::array<wope::u32, kCarCount> standings{{0U, 1U, 2U, 3U, 4U, 5U}};
    std::vector<LapLogEntry> lap_log{};
    wope::fx::LayeredParticleBuffer<kTrackLayerCount> skids{
        std::array<wope::usize, kTrackLayerCount>{kMaxSkids, kMaxSkids / 2U}};
    wope::fx::LayeredParticleBuffer<kTrackLayerCount> fx_particles{kMaxFxParticles};
    std::vector<wope::u8> destructibles_broken{};
    std::vector<AmbientBird> birds{};
    wope::DeterministicRng rng{0xF1C4002026ULL};
};

struct LapCompletedEvent {
    LapLogEntry entry{};
};

struct RaceFinishedEvent {
    wope::u32 car_index{0U};
    wope::u32 position{1U};
    wope::f32 finish_time{0.0F};
    bool is_player{false};
};

struct SfxEvent {
    SfxId id{SfxId::MenuTick};
    wope::f32 pitch_hint{1.0F};
    bool has_pos{false};
    wope::Vec2 world_pos{0.0F, 0.0F};
};

}  // namespace f1_racer
