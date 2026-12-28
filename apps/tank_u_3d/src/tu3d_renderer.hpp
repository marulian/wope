#pragma once

#include <span>
#include <vector>

#include <entt/entity/fwd.hpp>

#include "tu3d_assets.hpp"
#include "tu3d_components.hpp"
#include "tu3d_stages.hpp"
#include "tu3d_types.hpp"
#include "wope/renderer/anim3d.hpp"
#include "wope/renderer/effects3d.hpp"
#include "wope/renderer/renderer3d.hpp"

namespace tank_u_3d {

/// Self-contained 3D top-down perspective renderer for Tank U 3D (headless-capable for tests).
class TankU3DRenderer : wope::NonCopyable {
public:
    TankU3DRenderer() = default;

    void initialize(wope::u32 viewport_width = kViewportWidth,
                    wope::u32 viewport_height = kViewportHeight);

    void set_camera_preset(CameraPreset preset) noexcept;
    void cycle_camera_preset() noexcept;
    [[nodiscard]] CameraPreset camera_preset() const noexcept { return camera_preset_; }

    void set_debug_wireframes(bool enabled) noexcept { debug_wireframes_ = enabled; }
    void toggle_debug_wireframes() noexcept { debug_wireframes_ = !debug_wireframes_; }
    [[nodiscard]] bool debug_wireframes() const noexcept { return debug_wireframes_; }

    void clear_fx() noexcept;
    void consume_sim_events(std::span<const SimEvent> events);
    void update(wope::f32 dt, const entt::registry& registry,
                const TankU3DStateComponent& state);

    void render(const entt::registry& registry, const TankU3DStateComponent& state);

    [[nodiscard]] const wope::PixelBuffer& color_buffer() const noexcept {
        return rasterizer_.color_buffer();
    }
    [[nodiscard]] const wope::Rasterizer3D& rasterizer() const noexcept { return rasterizer_; }
    [[nodiscard]] const wope::Camera3D& camera() const noexcept { return rasterizer_.camera(); }
    [[nodiscard]] const Assets3D& assets() const noexcept { return assets_; }
    [[nodiscard]] wope::f32 pursuit_danger_01() const noexcept { return pursuit_danger_01_; }
    [[nodiscard]] wope::f32 anim_time() const noexcept { return anim_time_; }
    [[nodiscard]] wope::usize active_destruction_count() const noexcept {
        return destructions_.size();
    }
    [[nodiscard]] wope::usize active_particle_count() const noexcept { return particles_.size(); }
    [[nodiscard]] wope::usize active_shockwave_count() const noexcept { return shockwaves_.size(); }
    [[nodiscard]] wope::usize active_decal_count() const noexcept { return decals_.size(); }

private:
    struct ActiveDestruction3D {
        bool is_brick{false};
        PropKind prop_kind{PropKind::SupplyCrate};
        wope::Vec3 world_pos{0.0F, 0.0F, 0.0F};
        wope::DestructionAnimState anim{};
    };

    struct TransientLight3D {
        wope::Vec3 pos{0.0F, 0.0F, 0.0F};
        wope::Color color{255U, 210U, 130U, 255U};
        wope::f32 radius{7.0F};
        wope::f32 intensity{1.2F};
        wope::f32 life{0.0F};
        wope::f32 max_life{0.25F};
    };

    struct TankAnimState3D {
        wope::u32 sim_id{0U};
        wope::Spring1D pitch_spring{};
        wope::Spring1D roll_spring{};
        Direction last_facing{Direction::Up};
        wope::Vec2 last_sim_pos{0.0F, 0.0F};
        wope::f32 muzzle_flash_timer{0.0F};
        wope::f32 exhaust_acc{0.0F};
        wope::f32 damage_smoke_acc{0.0F};
        wope::f32 hit_flash_timer{0.0F};
        bool seen_this_frame{false};
    };

    void rebuild_terrain_if_needed(const entt::registry& registry,
                                   const TankU3DStateComponent& state);
    void spawn_transient_light(wope::Vec3 pos, wope::Color color, wope::f32 radius,
                               wope::f32 intensity, wope::f32 duration);
    TankAnimState3D& find_or_create_tank_anim(wope::u32 sim_id, Direction facing,
                                              wope::Vec2 sim_pos);
    [[nodiscard]] const TankAnimState3D* find_tank_anim(wope::u32 sim_id) const noexcept;
    void render_destructible_props(const TankU3DStateComponent& state);
    void render_active_destructions();
    void render_giant_enemy(const GiantEnemyState& giant);

    wope::Rasterizer3D rasterizer_{};
    Assets3D assets_{};
    TerrainMeshSet terrain_meshes_{};
    wope::u32 cached_map_revision_{0U};
    wope::u32 cached_stage_index_{0U};
    bool terrain_built_{false};
    bool stage_cached_{false};

    CameraPreset camera_preset_{CameraPreset::Tactical3D};
    wope::OrbitCameraRig3D camera_rig_{};

    wope::f32 anim_time_{0.0F};
    bool debug_wireframes_{false};

    // 3D Visual SFX buffers.
    wope::fx::ParticleBuffer3D particles_{420U, 0x51A7BEEF12345678ULL};
    wope::fx::ShockwaveBuffer3D shockwaves_{36U};
    wope::fx::DecalBuffer3D decals_{128U};
    wope::fx::SparkStreakBuffer3D spark_streaks_{112U, 0x57EA4123456789ABULL};

    // Per-prop / per-brick multi-stage destruction animations & lingering smoke drivers.
    std::vector<ActiveDestruction3D> destructions_{};
    std::vector<TransientLight3D> transient_lights_{};
    std::vector<TankAnimState3D> tank_anims_{};

    // Giant Enemy procedural visual springs, collapse driver, exhaust timer & proximity danger.
    wope::Spring1D giant_hit_spring_{};
    wope::DestructionAnimState giant_death_anim_{};
    wope::f32 giant_stack_smoke_acc_{0.0F};
    wope::f32 pursuit_danger_01_{0.0F};
    wope::Vec3 local_player_world_pos_{13.0F, 0.0F, 24.0F};
    bool has_local_player_world_{false};

    // Screen-space explosion/stomp/damage flash state.
    wope::Color flash_color_{255U, 210U, 150U, 255U};
    wope::f32 flash_strength_{0.0F};

    std::vector<wope::Vec3> tank_world_positions_{};
};

}  // namespace tank_u_3d
