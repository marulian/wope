#include "wope/renderer/pixel_buffer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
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
    const i64 x0 = std::max<i64>(0, x);
    const i64 y0 = std::max<i64>(0, y);
    const i64 x1 = std::min<i64>(static_cast<i64>(width_), static_cast<i64>(x) + static_cast<i64>(w));
    const i64 y1 = std::min<i64>(static_cast<i64>(height_), static_cast<i64>(y) + static_cast<i64>(h));
    for (i64 py = y0; py < y1; ++py) {
        const usize row_off = static_cast<usize>(py) * static_cast<usize>(width_);
        for (i64 px = x0; px < x1; ++px) {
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
    const i64 x_end = static_cast<i64>(x) + static_cast<i64>(w);
    const i64 y_end = static_cast<i64>(y) + static_cast<i64>(h);
    const i64 x0 = std::max<i64>(0, x);
    const i64 x1 = std::min<i64>(static_cast<i64>(width_), x_end);
    const i64 y0 = std::max<i64>(0, y);
    const i64 y1 = std::min<i64>(static_cast<i64>(height_), y_end);

    if (y >= 0 && static_cast<u32>(y) < height_) {
        for (i64 px = x0; px < x1; ++px) {
            set_pixel(static_cast<i32>(px), y, color);
        }
    }
    const i64 bottom_y = y_end - 1;
    if (bottom_y >= 0 && bottom_y < static_cast<i64>(height_)) {
        for (i64 px = x0; px < x1; ++px) {
            set_pixel(static_cast<i32>(px), static_cast<i32>(bottom_y), color);
        }
    }
    if (x >= 0 && static_cast<u32>(x) < width_) {
        for (i64 py = y0; py < y1; ++py) {
            set_pixel(x, static_cast<i32>(py), color);
        }
    }
    const i64 right_x = x_end - 1;
    if (right_x >= 0 && right_x < static_cast<i64>(width_)) {
        for (i64 py = y0; py < y1; ++py) {
            set_pixel(static_cast<i32>(right_x), static_cast<i32>(py), color);
        }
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
    if (empty() || thickness <= 0 || !std::isfinite(a.x) || !std::isfinite(a.y) ||
        !std::isfinite(b.x) || !std::isfinite(b.y)) {
        return;
    }
    const f32 len = distance(a, b);
    if (!std::isfinite(len)) {
        return;
    }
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

void PixelBuffer::outline_region(i32 x, i32 y, i32 w, i32 h, Color color, bool eight_way) {
    if (w <= 0 || h <= 0 || empty()) {
        return;
    }
    const i64 rx0 = std::max<i64>(0, x);
    const i64 ry0 = std::max<i64>(0, y);
    const i64 rx1 =
        std::min<i64>(static_cast<i64>(width_), static_cast<i64>(x) + static_cast<i64>(w));
    const i64 ry1 =
        std::min<i64>(static_cast<i64>(height_), static_cast<i64>(y) + static_cast<i64>(h));
    if (rx1 <= rx0 || ry1 <= ry0) {
        return;
    }

    const i32 cw = static_cast<i32>(rx1 - rx0);
    const i32 ch = static_cast<i32>(ry1 - ry0);
    const i32 ox = static_cast<i32>(rx0);
    const i32 oy = static_cast<i32>(ry0);

    std::vector<u8> mask(static_cast<usize>(cw) * static_cast<usize>(ch), 0U);
    for (i32 py = 0; py < ch; ++py) {
        const usize row_off = static_cast<usize>(py) * static_cast<usize>(cw);
        for (i32 px = 0; px < cw; ++px) {
            if (get_pixel(ox + px, oy + py).a >= 128U) {
                mask[row_off + static_cast<usize>(px)] = 1U;
            }
        }
    }

    const auto is_solid = [&](i32 px, i32 py) -> bool {
        if (px < 0 || py < 0 || px >= cw || py >= ch) {
            return false;
        }
        return mask[static_cast<usize>(py) * static_cast<usize>(cw) + static_cast<usize>(px)] != 0U;
    };

    for (i32 py = 0; py < ch; ++py) {
        for (i32 px = 0; px < cw; ++px) {
            if (is_solid(px, py)) {
                continue;
            }
            bool touch = is_solid(px - 1, py) || is_solid(px + 1, py) || is_solid(px, py - 1) ||
                         is_solid(px, py + 1);
            if (!touch && eight_way) {
                touch = is_solid(px - 1, py - 1) || is_solid(px + 1, py - 1) ||
                        is_solid(px - 1, py + 1) || is_solid(px + 1, py + 1);
            }
            if (touch) {
                set_pixel(ox + px, oy + py, color);
            }
        }
    }
}

void PixelBuffer::outline(Color color, bool eight_way) {
    if (empty()) {
        return;
    }
    const u32 max_i32 = static_cast<u32>(std::numeric_limits<i32>::max());
    outline_region(0, 0, static_cast<i32>(std::min(width_, max_i32)),
                   static_cast<i32>(std::min(height_, max_i32)), color, eight_way);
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
