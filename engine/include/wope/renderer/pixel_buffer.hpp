#pragma once

/**
 * @file pixel_buffer.hpp
 * @brief Bounds-checked CPU RGBA32 surface for procedural pixel-art and cutout texture generation.
 */

#include <vector>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {

/// Software RGBA32 pixel buffer for procedural tilesets, spritesheets, and track/map textures.
class PixelBuffer {
public:
    PixelBuffer() = default;
    PixelBuffer(u32 width, u32 height, Color fill = Color{0U, 0U, 0U, 0U});

    [[nodiscard]] u32 width() const noexcept { return width_; }
    [[nodiscard]] u32 height() const noexcept { return height_; }
    [[nodiscard]] bool empty() const noexcept {
        return width_ == 0U || height_ == 0U || pixels_.empty();
    }
    [[nodiscard]] const u8* data() const noexcept { return pixels_.data(); }
    [[nodiscard]] u8* data() noexcept { return pixels_.data(); }
    [[nodiscard]] const std::vector<u8>& bytes() const noexcept { return pixels_; }
    [[nodiscard]] std::vector<u8>& bytes() noexcept { return pixels_; }

    void clear(Color color) noexcept;
    void set_pixel(i32 x, i32 y, Color color) noexcept;
    [[nodiscard]] Color get_pixel(i32 x, i32 y) const noexcept;

    void fill_rect(i32 x, i32 y, i32 w, i32 h, Color color) noexcept;
    void fill_rect_bayer(i32 x, i32 y, i32 w, i32 h, Color color, u8 bayer_level) noexcept;
    void stroke_rect(i32 x, i32 y, i32 w, i32 h, Color color) noexcept;
    void fill_circle(i32 cx, i32 cy, i32 radius, Color color) noexcept;
    void fill_circle_bayer(i32 cx, i32 cy, i32 radius, Color color, u8 bayer_level) noexcept;
    void draw_line(Vec2 a, Vec2 b, Color color, i32 thickness = 1) noexcept;

    /// Bakes a 4-cell-wide progressive cutout Bayer smoke puff sprite strip
    /// (stages 0..3 from dense dark core to airy light wisp, strictly a == 0 or a == 255).
    void bake_smoke_puff_strip(i32 origin_x, i32 origin_y, i32 cell_size, Color dark_col,
                               Color mid_col, Color light_col) noexcept;

    /// Adds a 1px silhouette outline around opaque pixels inside the clipped region [x,x+w) x [y,y+h).
    void outline_region(i32 x, i32 y, i32 w, i32 h, Color color, bool eight_way = false);
    /// Adds a 1px silhouette outline around opaque pixels across the entire buffer.
    void outline(Color color, bool eight_way = false);

    /// Sanitizes pixel alpha in place to enforce WOPE's cutout-only transparency contract.
    void sanitize_in_place(TextureAlphaMode mode) noexcept;

    /// Returns a sanitized RGBA32 byte vector ready for Renderer::create_texture_rgba.
    [[nodiscard]] std::vector<u8> sanitized(TextureAlphaMode mode) const;

    /// Sanitizes in place and moves the underlying RGBA32 byte vector out of the buffer.
    [[nodiscard]] std::vector<u8> take_sanitized(TextureAlphaMode mode) noexcept;

private:
    u32 width_{0U};
    u32 height_{0U};
    std::vector<u8> pixels_{};
};

}  // namespace wope
