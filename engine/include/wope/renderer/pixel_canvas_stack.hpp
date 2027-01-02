#pragma once

/**
 * @file pixel_canvas_stack.hpp
 * @brief Standard multi-pass offscreen pixel-art render target stack (world + HUD + cutout UI -> screen).
 */

#include "wope/core/types.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {

class Renderer;

struct PixelCanvasStackConfig {
    u32 world_width{0U};
    u32 world_height{0U};
    u32 hud_width{0U};
    u32 hud_height{0U};
    u32 ui_width{0U};
    u32 ui_height{0U};
    u32 screen_width{0U};
    u32 screen_height{0U};
    ScaleMode world_scale_mode{ScaleMode::PixelArt};
    ScaleMode hud_scale_mode{ScaleMode::PixelArt};
    ScaleMode ui_scale_mode{ScaleMode::Nearest};
    ScaleMode screen_scale_mode{ScaleMode::PixelArt};
};

/// Owns and composites WOPE's unified 1:1 pixel-grid offscreen render targets:
/// - `world`: oversized 1:1 native-art playfield canvas (opaque)
/// - `hud`: optional top/bottom telemetry bar canvas (opaque)
/// - `ui`: optional full-screen cutout overlay canvas (alpha 0 or 255)
/// - `screen`: native composite canvas presented letterboxed to the window
class PixelCanvasStack : NonCopyable {
public:
    PixelCanvasStack() = default;
    ~PixelCanvasStack() = default;

    bool initialize(Renderer& renderer, const PixelCanvasStackConfig& config);
    void shutdown(Renderer& renderer) noexcept;

    [[nodiscard]] const PixelCanvasStackConfig& config() const noexcept { return config_; }
    [[nodiscard]] TextureHandle world_target() const noexcept { return world_canvas_; }
    [[nodiscard]] TextureHandle hud_target() const noexcept { return hud_canvas_; }
    [[nodiscard]] TextureHandle ui_target() const noexcept { return ui_canvas_; }
    [[nodiscard]] TextureHandle screen_target() const noexcept { return screen_canvas_; }

    /// Binds and clears the offscreen target; returns false without binding if target was not created.
    bool begin_world(Renderer& renderer, Color clear_color) const;
    bool begin_hud(Renderer& renderer) const;
    bool begin_hud(Renderer& renderer, Color clear_color) const;
    bool begin_ui(Renderer& renderer, Color clear_color = Color{0U, 0U, 0U, 0U}) const;
    bool begin_screen(Renderer& renderer, Color clear_color) const;

    void blit_world(Renderer& renderer, const RectF& src, const RectF& dst) const;
    void blit_hud(Renderer& renderer, const RectF& dst) const;
    void blit_ui(Renderer& renderer, const RectF& dst) const;
    void present_letterboxed(Renderer& renderer, Color letterbox_color,
                             bool integer_scale = false) const;
    [[nodiscard]] Vec2 map_output_to_screen(Vec2 output_point, Vec2 output_size,
                                            bool integer_scale = false,
                                            bool clamp_to_frame = true) const noexcept;

private:
    PixelCanvasStackConfig config_{};
    TextureHandle world_canvas_{};
    TextureHandle hud_canvas_{};
    TextureHandle ui_canvas_{};
    TextureHandle screen_canvas_{};
};

}  // namespace wope
