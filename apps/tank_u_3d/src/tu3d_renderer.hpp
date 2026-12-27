#pragma once

#include <span>
#include <vector>

#include <entt/entity/fwd.hpp>

#include "tu3d_assets.hpp"
#include "tu3d_components.hpp"
#include "tu3d_stages.hpp"
#include "tu3d_types.hpp"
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

private:
    void rebuild_terrain_if_needed(const entt::registry& registry,
                                   const TankU3DStateComponent& state);

    wope::Rasterizer3D rasterizer_{};
    Assets3D assets_{};
    TerrainMeshSet terrain_meshes_{};
    wope::u32 cached_map_revision_{0U};
    bool terrain_built_{false};

    CameraPreset camera_preset_{CameraPreset::Tactical3D};
    wope::OrbitCameraRig3D camera_rig_{};

    wope::f32 anim_time_{0.0F};
    bool debug_wireframes_{false};
    wope::fx::ParticleBuffer3D particles_{220U, 0x51A7BEEF12345678ULL};
    std::vector<wope::Vec3> tank_world_positions_{};
};

}  // namespace tank_u_3d
