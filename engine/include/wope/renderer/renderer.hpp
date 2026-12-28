#pragma once

/**
 * @file renderer.hpp
 * @brief 2D pixel-art renderer boundary encapsulating SDL3's SDL_Renderer.
 */

#include <memory>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {

class Window;

struct RendererConfig {
    bool vsync{true};
    bool debug_mode{false};
    u32 logical_width{0};
    u32 logical_height{0};
    bool integer_scale{true};
    Color clear_color{8, 24, 32, 255};
    bool adaptive_vsync{false};
};

class Renderer : NonCopyable {
public:
    explicit Renderer(RendererConfig config = {});
    ~Renderer();

    bool initialize(Window& window);
    void shutdown();

    bool set_vsync(VSyncMode mode) noexcept;
    [[nodiscard]] VSyncMode vsync_mode() const noexcept;

    void set_clear_color(Color color) noexcept;
    void clear(Color color);
    void begin_frame();
    void end_frame();

    [[nodiscard]] TextureHandle create_texture_rgba(
        u32 width, u32 height, const u8* rgba_pixels,
        TextureAlphaMode alpha_mode = TextureAlphaMode::Cutout);
    [[nodiscard]] TextureHandle create_streaming_texture_rgba(
        u32 width, u32 height, ScaleMode scale_mode = ScaleMode::PixelArt,
        TextureAlphaMode alpha_mode = TextureAlphaMode::Opaque);
    bool update_texture_rgba(TextureHandle handle, u32 width, u32 height,
                             const u8* rgba_pixels,
                             TextureAlphaMode alpha_mode = TextureAlphaMode::Opaque);
    [[nodiscard]] TextureHandle create_render_target(
        u32 width, u32 height, ScaleMode scale_mode = ScaleMode::PixelArt,
        TextureAlphaMode alpha_mode = TextureAlphaMode::Opaque);
    void set_render_target(TextureHandle target);
    void destroy_texture(TextureHandle handle);

    [[nodiscard]] Vec2 output_size() const noexcept;

    void draw_texture(TextureHandle texture, const RectF& src, const RectF& dst,
                      FlipMode flip = FlipMode::None);
    void draw_rect_filled(const RectF& rect, Color color);
    void draw_rect_outline(const RectF& rect, Color color);
    void draw_point(Vec2 point, Color color);
    void draw_line(Vec2 a, Vec2 b, Color color);
    void draw_circle_outline(Vec2 center, i32 radius, Color color);
    void draw_circle_filled(Vec2 center, i32 radius, Color color);
    void draw_dithered_triangle(Vec2 p0, Vec2 p1, Vec2 p2, Color color, u8 dither_step = 2U);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_{};
    RendererConfig config_{};
};

}  // namespace wope
