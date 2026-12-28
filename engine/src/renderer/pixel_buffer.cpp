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

void PixelBuffer::fill_rect_bayer(i32 x, i32 y, i32 w, i32 h, Color color,
                                  u8 bayer_level) noexcept {
    if (w <= 0 || h <= 0 || empty() || bayer_level == 0U) {
        return;
    }
    if (bayer_level >= 16U) {
        fill_rect(x, y, w, h, color);
        return;
    }
    const i64 x0 = std::max<i64>(0, x);
    const i64 y0 = std::max<i64>(0, y);
    const i64 x1 =
        std::min<i64>(static_cast<i64>(width_), static_cast<i64>(x) + static_cast<i64>(w));
    const i64 y1 =
        std::min<i64>(static_cast<i64>(height_), static_cast<i64>(y) + static_cast<i64>(h));
    for (i64 py = y0; py < y1; ++py) {
        const u32 uy = static_cast<u32>(py);
        const usize row_off = static_cast<usize>(py) * static_cast<usize>(width_);
        for (i64 px = x0; px < x1; ++px) {
            if (!bayer4x4_pass(static_cast<u32>(px), uy, bayer_level)) {
                continue;
            }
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

void PixelBuffer::fill_circle_bayer(i32 cx, i32 cy, i32 radius, Color color,
                                    u8 bayer_level) noexcept {
    if (radius < 0 || empty() || bayer_level == 0U) {
        return;
    }
    if (bayer_level >= 16U) {
        fill_circle(cx, cy, radius, color);
        return;
    }
    const i64 r64 = static_cast<i64>(radius);
    const i64 r2 = r64 * r64;
    const i64 cx64 = static_cast<i64>(cx);
    const i64 cy64 = static_cast<i64>(cy);
    const i64 x0 = std::max<i64>(0, cx64 - r64);
    const i64 y0 = std::max<i64>(0, cy64 - r64);
    const i64 x1 = std::min<i64>(static_cast<i64>(width_) - 1, cx64 + r64);
    const i64 y1 = std::min<i64>(static_cast<i64>(height_) - 1, cy64 + r64);
    for (i64 py = y0; py <= y1; ++py) {
        const i64 dy = py - cy64;
        const i64 dy2 = dy * dy;
        const u32 uy = static_cast<u32>(py);
        const usize row_off = static_cast<usize>(py) * static_cast<usize>(width_);
        for (i64 px = x0; px <= x1; ++px) {
            const i64 dx = px - cx64;
            if (dx * dx + dy2 > r2) {
                continue;
            }
            if (!bayer4x4_pass(static_cast<u32>(px), uy, bayer_level)) {
                continue;
            }
            const usize idx = (row_off + static_cast<usize>(px)) * 4U;
            pixels_[idx + 0U] = color.r;
            pixels_[idx + 1U] = color.g;
            pixels_[idx + 2U] = color.b;
            pixels_[idx + 3U] = color.a;
        }
    }
}

void PixelBuffer::bake_smoke_puff_strip(i32 origin_x, i32 origin_y, i32 cell_size, Color dark_col,
                                        Color mid_col, Color light_col) noexcept {
    if (cell_size <= 0 || empty()) {
        return;
    }

    dark_col.a = 255U;
    mid_col.a = 255U;
    light_col.a = 255U;

    const i64 strip_w64 = static_cast<i64>(cell_size) * 4;
    const i32 strip_w =
        static_cast<i32>(std::min<i64>(strip_w64, std::numeric_limits<i32>::max()));
    fill_rect(origin_x, origin_y, strip_w, cell_size, Color{0U, 0U, 0U, 0U});

    struct Lobe {
        f32 cx;
        f32 cy;
        f32 r;
    };
    struct StageSpec {
        Lobe lobes[4];
        u8 core_level;
        u8 mid_level;
        u8 rim_level;
        Color core_col;
        Color mid_c;
        Color rim_col;
    };

    const StageSpec stages[4] = {
        {
            {{0.00F, 0.04F, 0.35F},
             {-0.15F, 0.02F, 0.25F},
             {0.15F, -0.02F, 0.24F},
             {0.02F, -0.13F, 0.23F}},
            16U,
            14U,
            10U,
            dark_col,
            mid_col,
            light_col,
        },
        {
            {{0.00F, 0.02F, 0.37F},
             {-0.17F, 0.04F, 0.25F},
             {0.17F, -0.04F, 0.25F},
             {-0.02F, -0.15F, 0.24F}},
            11U,
            8U,
            5U,
            dark_col,
            mid_col,
            light_col,
        },
        {
            {{0.00F, 0.00F, 0.38F},
             {-0.19F, 0.04F, 0.25F},
             {0.18F, -0.06F, 0.25F},
             {0.03F, -0.17F, 0.23F}},
            7U,
            5U,
            3U,
            mid_col,
            light_col,
            light_col,
        },
        {
            {{0.00F, -0.03F, 0.36F},
             {-0.20F, 0.02F, 0.23F},
             {0.19F, -0.08F, 0.23F},
             {-0.04F, -0.18F, 0.22F}},
            4U,
            2U,
            1U,
            light_col,
            light_col,
            light_col,
        },
    };

    const f32 inv_cell = 1.0F / static_cast<f32>(cell_size);
    for (i32 s = 0; s < 4; ++s) {
        const StageSpec& spec = stages[s];
        const i64 cell_x0 = static_cast<i64>(origin_x) + static_cast<i64>(s) * static_cast<i64>(cell_size);
        const i64 cell_y0 = static_cast<i64>(origin_y);
        for (i32 ly = 0; ly < cell_size; ++ly) {
            const i64 py = cell_y0 + static_cast<i64>(ly);
            if (py < 0 || py >= static_cast<i64>(height_)) {
                continue;
            }
            const f32 v = (static_cast<f32>(ly) + 0.5F) * inv_cell - 0.5F;
            for (i32 lx = 0; lx < cell_size; ++lx) {
                const i64 px = cell_x0 + static_cast<i64>(lx);
                if (px < 0 || px >= static_cast<i64>(width_)) {
                    continue;
                }
                const f32 u = (static_cast<f32>(lx) + 0.5F) * inv_cell - 0.5F;
                f32 min_norm_d = 10.0F;
                for (const Lobe& lobe : spec.lobes) {
                    const f32 du = u - lobe.cx;
                    const f32 dv = v - lobe.cy;
                    const f32 norm_d = std::sqrt(du * du + dv * dv) / lobe.r;
                    if (norm_d < min_norm_d) {
                        min_norm_d = norm_d;
                    }
                }
                if (min_norm_d > 1.0F) {
                    continue;
                }
                u8 level = spec.rim_level;
                Color col = spec.rim_col;
                if (min_norm_d <= 0.52F) {
                    level = spec.core_level;
                    col = spec.core_col;
                } else if (min_norm_d <= 0.78F) {
                    level = spec.mid_level;
                    col = spec.mid_c;
                }
                if (bayer4x4_pass(static_cast<u32>(lx), static_cast<u32>(ly), level)) {
                    set_pixel(static_cast<i32>(px), static_cast<i32>(py), col);
                }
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
