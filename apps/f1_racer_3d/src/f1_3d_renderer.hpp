#pragma once

#include <array>
#include <entt/entity/registry.hpp>
#include <vector>

#include "f1_3d_assets.hpp"
#include "f1_3d_types.hpp"
#include "f1_components.hpp"
#include "f1_tracks.hpp"
#include "f1_types.hpp"
#include "wope/core/rng.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/anim3d.hpp"
#include "wope/renderer/effects3d.hpp"
#include "wope/renderer/renderer3d.hpp"

namespace f1_racer_3d {

struct SkidMark3D {
    wope::Vec3 pos{0.0F, 0.02F, 0.0F};
    wope::f32 yaw{0.0F};
    wope::f32 pitch{0.0F};
    wope::Color color{24U, 26U, 30U, 255U};
};

struct CarVisualPose3D {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::f32 heading{0.0F};
    wope::f32 base_y{0.0F};
    wope::f32 pitch{0.0F};
    wope::u8 layer{f1_racer::kTrackLayerGround};
};

/// Visual-only per-car articulated animation & spring suspension state (never serialized in rollback).
struct CarAnimState3D {
    wope::Spring1D pitch_spring{};   // Braking nose dive (-) / throttle & ERS squat (+)
    wope::Spring1D roll_spring{};    // Lateral cornering & drift chassis roll
    wope::Spring1D heave_spring{};   // Kerb/gravel vibration & impact vertical heave
    wope::Spring1D yaw_wobble{};     // Collision recoil wobble
    wope::Spring1D drs_spring{};     // 0.0 = closed downforce flap, 1.0 = open DRS flap
    wope::f32 helmet_yaw{0.0F};      // Driver helmet look-into-corner angle (rad)
    wope::f32 helmet_roll{0.0F};     // Subtle lateral G-force head tilt (rad)
    wope::f32 brake_heat{0.0F};      // 0..1 brake disc orange-red thermal glow
    wope::f32 rear_light_glow{0.0F}; // 0..1 rear rain/ERS/braking LED intensity
    wope::f32 backfire_timer{0.0F};  // Exhaust backfire pop timer (s)
    wope::f32 wheel_heave_phase{0.0F};
    wope::f32 prev_speed{0.0F};
    wope::f32 cached_decel{0.0F};    // Fixed-tick (60 Hz) forward deceleration rate (sim units/s^2)
    wope::f32 prev_hit_cooldown{0.0F};
    wope::f32 prev_health{100.0F};
    bool prev_speed_valid{false};
    bool prev_ers{false};
};

/// Visual-only per-prop flying/toppling/shattering destruction animation + lingering smoke state.
struct DestructibleAnimInstance3D {
    wope::DestructionAnimState anim{};
    wope::Vec3 origin{0.0F, 0.0F, 0.0F};
    wope::Vec3 launch_vel{0.0F, 0.0F, 0.0F};
    wope::Vec3 pos_offset{0.0F, 0.0F, 0.0F};
    wope::Vec3 tumble_rot{0.0F, 0.0F, 0.0F};
    wope::Vec3 tumble_spin{0.0F, 0.0F, 0.0F};
    wope::f32 flash_timer{0.0F};  // Dynamic orange blast light timer (FuelDrum)
    wope::u8 kind{0U};
};

/// Headless-capable 3D software renderer, camera rig, and 3D visual FX controller for WOPE F1 Racer 3D.
class F1Racer3DRenderer {
public:
    /// Teleport distance threshold in 3D world units beyond which car render interpolation snaps cleanly.
    static constexpr wope::f32 kTeleportSnapWorldUnits = 20.0F;

    /// Computes the Z-rotation angle (rad) for the articulated DRS rear wing flap.
    /// Closed (`drs_t == 0`) pitches the rearward trailing edge (`-X`) UP (`-0.34 rad`) for high downforce;
    /// Open (`drs_t == 1`) flattens the flap horizontally (`0.0 rad`) to open the low-drag slot.
    [[nodiscard]] static constexpr wope::f32 drs_flap_angle_rad(wope::f32 drs_t) noexcept {
        const wope::f32 t = (drs_t < 0.0F) ? 0.0F : (drs_t > 1.0F ? 1.0F : drs_t);
        return -0.34F + t * 0.34F;
    }

    /// Returns the local hub Z offset (proud of wheel cap half-widths 0.13F front / 0.165F rear) for glowing brake discs.
    [[nodiscard]] static constexpr wope::f32 brake_glow_face_offset(bool is_front) noexcept {
        return is_front ? 0.145F : 0.180F;
    }

    F1Racer3DRenderer() = default;

    void initialize(wope::u32 width = kViewportWidth, wope::u32 height = kViewportHeight);

    void load_circuit(const f1_racer::TrackData& track, f1_racer::WeatherType weather,
                      bool force_rebuild = false);

    void clear_fx() noexcept;

    /// Snapshots previous-tick car visual poses and camera rig state before each fixed simulation tick.
    void capture_previous_state(const entt::registry& registry) noexcept;

    /// Forces all cars and camera tracking to snap cleanly without interpolation streak (reset / track change / race start).
    void snap_all() noexcept;

    void set_camera_preset(CameraViewPreset3D preset, bool snap = false) noexcept;
    void cycle_camera_preset() noexcept;
    [[nodiscard]] CameraViewPreset3D camera_preset() const noexcept { return preset_; }

    /// Sets camera zoom immediately (clamped to [kMinCameraZoom, kMaxCameraZoom]).
    /// During active racing ticks, zoom is dynamically driven from local car speed.
    void set_zoom(wope::f32 zoom) noexcept;
    [[nodiscard]] wope::f32 zoom() const noexcept { return zoom_; }

    void add_camera_trauma(wope::f32 amount) noexcept { camera_rig_.add_trauma(amount); }
    void set_lightning_flash(wope::f32 intensity) noexcept {
        lightning_flash_ = intensity < 0.0F ? 0.0F : (intensity > 1.0F ? 1.0F : intensity);
    }
    void trigger_impact_flash(wope::f32 strength,
                              wope::Color tint = {255U, 198U, 112U, 255U}) noexcept;

    /// Fixed-rate (60 Hz) visual update: FPS-invariant FX emission (skidmarks, particles, debris, smoke) and phase-locked gameplay camera.
    void fixed_update(wope::f32 fixed_dt, const entt::registry& registry,
                      const f1_racer::TrackData& track, const f1_racer::RaceStateComponent& state,
                      entt::entity local_car);

    /// Render-rate visual update: smooth particle motion, springs, wheel spin, visual steering, birds, visual clock, and showcase/paused camera.
    void update_visuals(wope::f32 dt, const entt::registry& registry,
                        const f1_racer::TrackData& track, f1_racer::RaceStateComponent& state,
                        entt::entity local_car);

    /// Convenience combined step (`fixed_update` + `update_visuals`) for single-step headless callers.
    void update(wope::f32 dt, entt::registry& registry, const f1_racer::TrackData& track,
                f1_racer::RaceStateComponent& state, entt::entity local_car);

    /// Evaluates the interpolated visual pose (sim pos, shortest-arc heading, elevation, ramp pitch) for a car entity at `alpha` in `[0, 1]`.
    [[nodiscard]] CarVisualPose3D interpolated_car_pose(
        entt::entity entity, const entt::registry& registry, const f1_racer::TrackData& track,
        wope::f32 alpha = 1.0F) const noexcept;

    void render(const entt::registry& registry, const f1_racer::TrackData& track,
                const f1_racer::RaceStateComponent& state, entt::entity local_car,
                wope::f32 alpha = 1.0F);

    [[nodiscard]] const wope::Rasterizer3D& rasterizer() const noexcept { return rasterizer_; }
    [[nodiscard]] const wope::OrbitCameraRig3D& camera_rig() const noexcept { return camera_rig_; }
    [[nodiscard]] const F1AssetLibrary3D& assets() const noexcept { return assets_; }
    [[nodiscard]] const CircuitScene3D& circuit_scene() const noexcept { return scene_; }
    [[nodiscard]] wope::usize active_particle_count() const noexcept { return particles_.size(); }
    [[nodiscard]] wope::u64 total_particles_emitted() const noexcept {
        return total_particles_emitted_;
    }
    [[nodiscard]] wope::usize active_shockwave_count() const noexcept { return shockwaves_.size(); }
    [[nodiscard]] wope::usize active_decal_count() const noexcept { return decals_.size(); }
    [[nodiscard]] wope::usize active_spark_streak_count() const noexcept {
        return spark_streaks_.size();
    }
    [[nodiscard]] wope::usize active_destruction_count() const noexcept;
    [[nodiscard]] const CarAnimState3D& car_anim_state(wope::usize car_index) const noexcept {
        return car_anims_[car_index % f1_racer::kCarCount];
    }
    [[nodiscard]] const std::vector<DestructibleAnimInstance3D>& destructible_anims() const noexcept {
        return destructible_anims_;
    }
    [[nodiscard]] wope::usize skid_count() const noexcept { return skids_.size(); }
    [[nodiscard]] wope::f32 visual_clock() const noexcept { return visual_clock_; }

private:
    struct PrevCarVisualState {
        wope::Vec2 prev_pos{0.0F, 0.0F};
        wope::f32 prev_heading{0.0F};
        wope::u8 prev_layer{f1_racer::kTrackLayerGround};
        wope::f32 prev_visual_y{0.0F};
        bool prev_visual_y_valid{false};
        bool snap{true};
    };

    void add_skid_mark(wope::Vec3 pos, wope::f32 yaw, wope::f32 pitch, wope::Color color);
    void snap_camera_to_state(const entt::registry& registry, const f1_racer::TrackData& track,
                              const f1_racer::RaceStateComponent& state,
                              entt::entity local_car) noexcept;
    void update_birds(wope::f32 dt, const entt::registry& registry,
                      const f1_racer::TrackData& track, f1_racer::RaceStateComponent& state);
    void update_dynamic_point_lights(const entt::registry& registry,
                                     const f1_racer::TrackData& track,
                                     wope::Vec3 cam_focus, wope::f32 cull_dist_sq,
                                     wope::f32 alpha);
    void render_props(wope::Vec3 cam_focus, wope::f32 cull_radius,
                      f1_racer::WeatherType weather);
    void render_destructibles(const f1_racer::TrackData& track,
                              const f1_racer::RaceStateComponent& state, wope::Vec3 cam_focus,
                              wope::f32 cull_dist_sq);
    void render_spectators(const f1_racer::TrackData& track, wope::Vec3 cam_focus,
                           wope::f32 cull_dist_sq);
    void render_cars(const entt::registry& registry, const f1_racer::TrackData& track,
                     const f1_racer::RaceStateComponent& state, wope::f32 alpha);
    void render_birds(const f1_racer::RaceStateComponent& state, wope::Vec3 cam_focus,
                      wope::f32 cull_dist_sq);
    void render_gantry_lights(const f1_racer::RaceStateComponent& state);

    wope::Rasterizer3D rasterizer_{};
    wope::OrbitCameraRig3D camera_rig_{};
    F1AssetLibrary3D assets_{};
    CircuitScene3D scene_{};
    bool has_scene_{false};

    CameraViewPreset3D preset_{CameraViewPreset3D::BroadcastTilt};
    wope::f32 zoom_{f1_racer::kSpeedZoomStartZoom};
    wope::f32 visual_clock_{0.0F};
    wope::f32 lightning_flash_{0.0F};
    wope::f32 impact_flash_strength_{0.0F};
    wope::Color impact_flash_tint_{255U, 198U, 112U, 255U};
    wope::f32 speed_vignette_level_{0.0F};
    wope::f32 env_smoke_timer_{0.0F};
    wope::Vec3 smooth_look_ahead_{0.0F, 0.0F, 0.0F};
    wope::f32 smooth_focus_y_{0.25F};
    bool snap_camera_next_{true};
    bool camera_fixed_stepped_{false};

    // Double-buffered visual-only car poses (strictly outside rollback serialization).
    std::array<PrevCarVisualState, f1_racer::kCarCount> prev_cars_{};
    std::array<wope::f32, f1_racer::kCarCount> curr_visual_y_{};
    std::array<wope::Vec2, f1_racer::kCarCount> curr_visual_y_pos_{};
    std::array<bool, f1_racer::kCarCount> curr_visual_y_valid_{};

    // Per-car visual animation, spring dynamics & FX tracking.
    std::array<wope::f32, f1_racer::kCarCount> wheel_spin_{};
    std::array<wope::f32, f1_racer::kCarCount> steer_visual_{};
    std::array<CarAnimState3D, f1_racer::kCarCount> car_anims_{};
    std::array<wope::Vec2, f1_racer::kCarCount> last_skid_pos_{};
    std::array<bool, f1_racer::kCarCount> last_skid_valid_{};
    std::array<bool, f1_racer::kCarCount> prev_destroyed_{};
    std::vector<wope::u8> prev_broken_{};
    std::vector<DestructibleAnimInstance3D> destructible_anims_{};

    // 3D VFX buffers & capped ring buffer of permanent tire skidmarks.
    wope::fx::ParticleBuffer3D particles_{420U, 0xF13D9922A1B2C3D4ULL};
    wope::fx::ShockwaveBuffer3D shockwaves_{24U};
    wope::fx::DecalBuffer3D decals_{96U};
    wope::fx::SparkStreakBuffer3D spark_streaks_{96U, 0xF13D57EA12345678ULL};
    wope::u64 total_particles_emitted_{0ULL};
    std::vector<SkidMark3D> skids_{};
    wope::usize skid_write_idx_{0U};
    wope::DeterministicRng fx_rng_{0xF13DF13D12345678ULL};
    wope::DeterministicRng bird_rng_{0xB18DF13D87654321ULL};
};

}  // namespace f1_racer_3d
