#pragma once

/**
 * @file cs_render.hpp
 * @brief World-space VFX overlay system and pixel-art HUD / modal UI renderers for Crimson Survivor.
 */

#include <entt/entity/registry.hpp>

#include "cs_simulation.hpp"
#include "cs_types.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/system.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {
class Renderer;
}

namespace crimson_survivor {

class WorldFxRenderSystem final : public wope::ecs::ISystem {
public:
    WorldFxRenderSystem(wope::Renderer& renderer, const CrimsonSimulation& sim,
                        const SpriteAtlasHandles& textures, wope::TextureHandle cloud_shadow_tex);

    void set_debug_overlay(bool enabled) noexcept { debug_overlay_ = enabled; }
    [[nodiscard]] bool debug_overlay() const noexcept { return debug_overlay_; }
    void set_clock(wope::f32 clock_sec) noexcept { clock_sec_ = clock_sec; }

    /// Drawn after tilemap and before sprites (ground shadows, garlic aura, boss telegraphs).
    void render_ground(entt::registry& registry, const wope::components::WorldCanvasFrame& frame);

    /// Drawn after sprites (orbitals, whip slashes, lightning, particles, damage numbers, weather).
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    wope::Renderer& renderer_;
    const CrimsonSimulation& sim_;
    SpriteAtlasHandles textures_{};
    wope::TextureHandle cloud_shadow_tex_{};
    wope::f32 clock_sec_{0.0F};
    bool debug_overlay_{false};
};

void render_hud_bar(wope::Renderer& renderer, const CrimsonSimulation& sim,
                    const SpriteAtlasHandles& textures, bool muted);

void render_ui_overlays(wope::Renderer& renderer, const CrimsonSimulation& sim,
                        const SpriteAtlasHandles& textures, wope::f32 ui_clock_sec,
                        bool debug_overlay);

}  // namespace crimson_survivor
