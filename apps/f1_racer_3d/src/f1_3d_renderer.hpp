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

/// Headless-capable 3D software renderer, camera rig, and 3D visual FX controller for WOPE F1 Racer 3D.
class F1Racer3DRenderer {
public:
    /// Teleport distance threshold in 3D world units beyond which car render interpolation snaps cleanly.
    static constexpr wope::f32 kTeleportSnapWorldUnits = 20.0F;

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

    /// Fixed-rate (60 Hz) visual update: FPS-invariant FX emission (skidmarks, particles, debris) and phase-locked gameplay camera.
    void fixed_update(wope::f32 fixed_dt, const entt::registry& registry,
                      const f1_racer::TrackData& track, const f1_racer::RaceStateComponent& state,
                      entt::entity local_car);

    /// Render-rate visual update: smooth particle motion, wheel spin, visual steering, birds, visual clock, and showcase/paused camera.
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
    void render_props(wope::Vec3 cam_focus, wope::f32 cull_radius);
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
    wope::Vec3 smooth_look_ahead_{0.0F, 0.0F, 0.0F};
    wope::f32 smooth_focus_y_{0.25F};
    bool snap_camera_next_{true};
    bool camera_fixed_stepped_{false};

    // Double-buffered visual-only car poses (strictly outside rollback serialization).
    std::array<PrevCarVisualState, f1_racer::kCarCount> prev_cars_{};
    std::array<wope::f32, f1_racer::kCarCount> curr_visual_y_{};
    std::array<wope::Vec2, f1_racer::kCarCount> curr_visual_y_pos_{};
    std::array<bool, f1_racer::kCarCount> curr_visual_y_valid_{};

    // Per-car visual animation & FX tracking.
    std::array<wope::f32, f1_racer::kCarCount> wheel_spin_{};
    std::array<wope::f32, f1_racer::kCarCount> steer_visual_{};
    std::array<wope::Vec2, f1_racer::kCarCount> last_skid_pos_{};
    std::array<bool, f1_racer::kCarCount> last_skid_valid_{};
    std::array<bool, f1_racer::kCarCount> prev_destroyed_{};
    std::vector<wope::u8> prev_broken_{};

    // 3D particles & capped ring buffer of permanent tire skidmarks.
    wope::fx::ParticleBuffer3D particles_{240U, 0xF13D9922A1B2C3D4ULL};
    wope::u64 total_particles_emitted_{0ULL};
    std::vector<SkidMark3D> skids_{};
    wope::usize skid_write_idx_{0U};
    wope::DeterministicRng fx_rng_{0xF13DF13D12345678ULL};
    wope::DeterministicRng bird_rng_{0xB18DF13D87654321ULL};
};

}  // namespace f1_racer_3d
