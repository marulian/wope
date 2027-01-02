#pragma once

/**
 * @file fpc_render.hpp
 * @brief Unified 1:1 pixel-art renderer for Florida Phone Call using wope::PixelCanvasStack
 *        (world + neon HUD + cutout phone/modal overlays -> letterboxed screen).
 */

#include <string_view>

#include "fpc_art.hpp"
#include "fpc_simulation.hpp"
#include "fpc_types.hpp"
#include "wope/core/types.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/renderer/pixel_canvas_stack.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {
class Renderer;
}

namespace florida_phone_call {

struct FpcRenderConfig {
    wope::f32 camera_zoom{kDefaultCameraZoom};
    bool debug_overlay{false};
    bool muted{false};
    wope::u32 fps{60U};
    std::string_view pacing_label{"VSYNC"};
};

/// Renders world tiles, decals, doors, weapons, entities, projectiles, explosions, crosshair,
/// Hotline-style neon HUD, boss bar, phone call briefing, and end screens onto ScaleMode::PixelArt
/// offscreen targets.
class FpcRenderer : public wope::NonCopyable {
public:
    FpcRenderer() = default;
    ~FpcRenderer() = default;

    bool initialize(wope::Renderer& renderer);
    void shutdown(wope::Renderer& renderer) noexcept;

    /// Executes the full multi-pass render pipeline and presents letterboxed to the window.
    void render_frame(wope::Renderer& renderer, const FpcSimulation& sim, wope::f32 ui_clock_sec,
                      const FpcRenderConfig& config);

    /// Individual render passes (exposed for modular testing or custom composition).
    void render_world_pass(wope::Renderer& renderer, const FpcSimulation& sim,
                           const wope::components::WorldCanvasFrame& frame, wope::f32 ui_clock_sec,
                           bool debug_overlay) const;
    void render_hud_pass(wope::Renderer& renderer, const HudSnapshot& hud, wope::f32 ui_clock_sec,
                         bool muted) const;
    void render_ui_overlay_pass(wope::Renderer& renderer, const FpcSimulation& sim,
                                const HudSnapshot& hud, wope::f32 ui_clock_sec,
                                const FpcRenderConfig& config) const;

    [[nodiscard]] const FpcArtAtlas& atlas() const noexcept { return atlas_; }
    [[nodiscard]] const wope::PixelCanvasStack& canvases() const noexcept { return canvases_; }

private:
    void draw_tilemap(wope::Renderer& renderer, const LevelGrid& level,
                      const wope::components::WorldCanvasFrame& frame,
                      wope::f32 ui_clock_sec) const;
    void draw_props_and_exit_car(wope::Renderer& renderer, const FpcSimulation& sim,
                                 const wope::components::WorldCanvasFrame& frame,
                                 wope::f32 ui_clock_sec) const;
    void draw_decals(wope::Renderer& renderer, const entt::registry& registry,
                     const wope::components::WorldCanvasFrame& frame) const;
    void draw_doors(wope::Renderer& renderer, const entt::registry& registry,
                    const wope::components::WorldCanvasFrame& frame) const;
    void draw_ground_weapons(wope::Renderer& renderer, const entt::registry& registry,
                             const wope::components::WorldCanvasFrame& frame,
                             wope::f32 ui_clock_sec) const;
    void draw_actors(wope::Renderer& renderer, const FpcSimulation& sim,
                     const wope::components::WorldCanvasFrame& frame, wope::f32 ui_clock_sec) const;
    void draw_combat_fx_and_ordnance(wope::Renderer& renderer, const FpcSimulation& sim,
                                     const wope::components::WorldCanvasFrame& frame,
                                     wope::f32 ui_clock_sec) const;
    void draw_reticle(wope::Renderer& renderer, const FpcSimulation& sim,
                      const wope::components::WorldCanvasFrame& frame,
                      wope::f32 ui_clock_sec) const;
    void draw_boss_health_bar(wope::Renderer& renderer, const BossHudSnapshot& boss,
                              wope::f32 ui_clock_sec) const;
    void draw_title_overlay(wope::Renderer& renderer, wope::f32 ui_clock_sec) const;
    void draw_phone_briefing_overlay(wope::Renderer& renderer, const LevelMetadata& meta,
                                     wope::f32 ui_clock_sec) const;
    void draw_pause_overlay(wope::Renderer& renderer) const;
    void draw_dead_overlay(wope::Renderer& renderer, const HudSnapshot& hud,
                           wope::f32 ui_clock_sec) const;
    void draw_stage_clear_overlay(wope::Renderer& renderer, const LevelMetadata& meta,
                                  const HudSnapshot& hud, wope::f32 ui_clock_sec) const;
    void draw_victory_overlay(wope::Renderer& renderer, const HudSnapshot& hud,
                              wope::f32 ui_clock_sec) const;

    wope::PixelCanvasStack canvases_{};
    FpcArtAtlas atlas_{};
};

}  // namespace florida_phone_call
