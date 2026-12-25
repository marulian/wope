#include "wope/renderer/pixel_buffer.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace wope {

PixelBuffer::PixelBuffer(u32 width, u32 height, Color fill)
    : width_(width),
      height_(height),
      pixels_(static_cast<usize>(width) * static_cast<usize>(height) * 4U, 0U) {
    if (fill.r != 0U || fill.g != 0U || fill.b != 0U || fill.a != 0U) {
        clear(fill);
    }
}

void PixelBuffer::clear(Color color) noexcept {
    const usize count = pixels_.size();
    for (usize i = 0U; i + 3U < count; i += 4U) {
        pixels_[i + 0U] = color.r;
        pixels_[i + 1U] = color.g;
        pixels_[i + 2U] = color.b;
        pixels_[i + 3U] = color.a;
    }
}

void PixelBuffer::set_pixel(i32 x, i32 y, Color color) noexcept {
    if (x < 0 || y < 0 || static_cast<u32>(x) >= width_ || static_cast<u32>(y) >= height_) {
        return;
    }
    const usize idx =
        (static_cast<usize>(y) * static_cast<usize>(width_) + static_cast<usize>(x)) * 4U;
    pixels_[idx + 0U] = color.r;
    pixels_[idx + 1U] = color.g;
    pixels_[idx + 2U] = color.b;
    pixels_[idx + 3U] = color.a;
}

Color PixelBuffer::get_pixel(i32 x, i32 y) const noexcept {
    if (x < 0 || y < 0 || static_cast<u32>(x) >= width_ || static_cast<u32>(y) >= height_) {
        return Color{0U, 0U, 0U, 0U};
    }
    const usize idx =
        (static_cast<usize>(y) * static_cast<usize>(width_) + static_cast<usize>(x)) * 4U;
    return Color{
        pixels_[idx + 0U],
        pixels_[idx + 1U],
        pixels_[idx + 2U],
        pixels_[idx + 3U],
    };
}

void PixelBuffer::fill_rect(i32 x, i32 y, i32 w, i32 h, Color color) noexcept {
    if (w <= 0 || h <= 0 || empty()) {
        return;
    }
    const i32 x0 = std::max(0, x);
    const i32 y0 = std::max(0, y);
    const i32 x1 = std::min(static_cast<i32>(width_), x + w);
    const i32 y1 = std::min(static_cast<i32>(height_), y + h);
    for (i32 py = y0; py < y1; ++py) {
        const usize row_off = static_cast<usize>(py) * static_cast<usize>(width_);
        for (i32 px = x0; px < x1; ++px) {
            const usize idx = (row_off + static_cast<usize>(px)) * 4U;
            pixels_[idx + 0U] = color.r;
            pixels_[idx + 1U] = color.g;
            pixels_[idx + 2U] = color.b;
            pixels_[idx + 3U] = color.a;
        }
    }
}

void PixelBuffer::stroke_rect(i32 x, i32 y, i32 w, i32 h, Color color) noexcept {
    if (w <= 0 || h <= 0 || empty()) {
        return;
    }
    for (i32 px = x; px < x + w; ++px) {
        set_pixel(px, y, color);
        set_pixel(px, y + h - 1, color);
    }
    for (i32 py = y; py < y + h; ++py) {
        set_pixel(x, py, color);
        set_pixel(x + w - 1, py, color);
    }
}

void PixelBuffer::fill_circle(i32 cx, i32 cy, i32 radius, Color color) noexcept {
    if (radius < 0 || empty()) {
        return;
    }
    const i32 r2 = radius * radius;
    for (i32 dy = -radius; dy <= radius; ++dy) {
        for (i32 dx = -radius; dx <= radius; ++dx) {
            if (dx * dx + dy * dy <= r2) {
                set_pixel(cx + dx, cy + dy, color);
            }
        }
    }
}

void PixelBuffer::draw_line(Vec2 a, Vec2 b, Color color, i32 thickness) noexcept {
    if (empty() || thickness <= 0) {
        return;
    }
    const f32 len = distance(a, b);
    const i32 steps = std::max(1, static_cast<i32>(std::ceil(len)));
    const i32 half_lo = -(thickness / 2);
    const i32 half_hi = half_lo + thickness - 1;
    for (i32 i = 0; i <= steps; ++i) {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(steps);
        const Vec2 p = lerp(a, b, t);
        const i32 px = static_cast<i32>(std::lround(p.x));
        const i32 py = static_cast<i32>(std::lround(p.y));
        for (i32 dy = half_lo; dy <= half_hi; ++dy) {
            for (i32 dx = half_lo; dx <= half_hi; ++dx) {
                set_pixel(px + dx, py + dy, color);
            }
        }
    }
}

void PixelBuffer::sanitize_in_place(TextureAlphaMode mode) noexcept {
    const usize count = pixels_.size();
    for (usize i = 0U; i + 3U < count; i += 4U) {
        if (mode == TextureAlphaMode::Opaque) {
            pixels_[i + 3U] = 255U;
        } else if (pixels_[i + 3U] < 128U) {
            pixels_[i + 0U] = 0U;
            pixels_[i + 1U] = 0U;
            pixels_[i + 2U] = 0U;
            pixels_[i + 3U] = 0U;
        } else {
            pixels_[i + 3U] = 255U;
        }
    }
}

std::vector<u8> PixelBuffer::sanitized(TextureAlphaMode mode) const {
    return sanitize_texture_alpha_rgba(width_, height_, pixels_.data(), mode);
}

std::vector<u8> PixelBuffer::take_sanitized(TextureAlphaMode mode) noexcept {
    sanitize_in_place(mode);
    width_ = 0U;
    height_ = 0U;
    return std::move(pixels_);
}

}  // namespace wope
