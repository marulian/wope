#pragma once

/**
 * @file render_types.hpp
 * @brief Strongly typed opaque resource handles and 2D rendering primitives.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace wope {

template <typename Tag>
struct Handle {
    u32 id{0};

    [[nodiscard]] constexpr bool valid() const noexcept { return id != 0; }
    constexpr bool operator==(const Handle&) const noexcept = default;
};

struct TextureTag {};
struct MeshTag {};
struct ShaderTag {};
struct MaterialTag {};

using TextureHandle = Handle<TextureTag>;
using MeshHandle = Handle<MeshTag>;
using ShaderHandle = Handle<ShaderTag>;
using MaterialHandle = Handle<MaterialTag>;

struct Color {
    u8 r{0};
    u8 g{0};
    u8 b{0};
    u8 a{255};

    constexpr bool operator==(const Color&) const noexcept = default;
};

/// Canonical 4x4 ordered Bayer threshold matrix (values 0..15) for cutout stippling & fades.
inline constexpr std::array<u8, 16> kBayer4x4 = {
    0U,  8U,  2U,  10U,
    12U, 4U,  14U, 6U,
    3U,  11U, 1U,  9U,
    15U, 7U,  13U, 5U,
};

/// Returns true when pixel (x, y) passes the 4x4 ordered Bayer cutout mask at `level_0_to_16`
/// (0 = always transparent, 16 = always opaque, 1..15 = ordered stipple coverage).
[[nodiscard]] constexpr bool bayer4x4_pass(u32 x, u32 y, u8 level_0_to_16) noexcept {
    if (level_0_to_16 >= 16U) {
        return true;
    }
    if (level_0_to_16 == 0U) {
        return false;
    }
    return level_0_to_16 > kBayer4x4[((y & 3U) << 2U) | (x & 3U)];
}

namespace detail {

[[nodiscard]] constexpr u8 clamp_color_channel(f32 v) noexcept {
    if (!(v > 0.0F)) {
        return 0U;
    }
    if (v >= 255.0F) {
        return 255U;
    }
    return static_cast<u8>(v + 0.5F);
}

}  // namespace detail

/// Scales RGB channels independently with clamping while preserving cutout alpha unchanged.
/// Defaulted template parameter avoids ADL ambiguity with existing game-local helpers.
template <typename = void>
[[nodiscard]] constexpr Color scale_color_rgb(Color c, f32 r_mul, f32 g_mul,
                                              f32 b_mul) noexcept {
    return Color{
        detail::clamp_color_channel(static_cast<f32>(c.r) * r_mul),
        detail::clamp_color_channel(static_cast<f32>(c.g) * g_mul),
        detail::clamp_color_channel(static_cast<f32>(c.b) * b_mul),
        c.a,
    };
}

/// Uniformly shades RGB channels by `mul` while preserving cutout alpha unchanged.
/// Defaulted template parameter avoids ADL ambiguity with existing game-local helpers.
template <typename = void>
[[nodiscard]] constexpr Color shade_color(Color c, f32 mul) noexcept {
    return scale_color_rgb(c, mul, mul, mul);
}

/// Linearly interpolates RGB channels between `a` and `b` for clamped `t` in [0, 1],
/// enforcing an explicit cutout-safe output `alpha` (default 255).
/// Defaulted template parameter avoids ADL ambiguity with existing game-local helpers.
template <typename = void>
[[nodiscard]] constexpr Color lerp_color_rgb(Color a, Color b, f32 t,
                                             u8 alpha = 255U) noexcept {
    const f32 cl = !(t > 0.0F) ? 0.0F : (t >= 1.0F ? 1.0F : t);
    return Color{
        detail::clamp_color_channel(static_cast<f32>(a.r) +
                                    (static_cast<f32>(b.r) - static_cast<f32>(a.r)) * cl),
        detail::clamp_color_channel(static_cast<f32>(a.g) +
                                    (static_cast<f32>(b.g) - static_cast<f32>(a.g)) * cl),
        detail::clamp_color_channel(static_cast<f32>(a.b) +
                                    (static_cast<f32>(b.b) - static_cast<f32>(a.b)) * cl),
        alpha,
    };
}

struct RectF {
    f32 x{0.0F};
    f32 y{0.0F};
    f32 w{0.0F};
    f32 h{0.0F};
};

enum class FlipMode : u8 {
    None = 0,
    Horizontal = 1,
    Vertical = 2
};

enum class ScaleMode : u8 {
    Nearest = 0,
    PixelArt = 1
};

enum class VSyncMode : i8 {
    Disabled = 0,
    Enabled = 1,
    Adaptive = -1
};

/// Computes an aspect-preserving destination rectangle inside output_size for reference_size.
[[nodiscard]] inline RectF compute_letterboxed_frame(Vec2 output_size, Vec2 reference_size,
                                                     bool integer_scale = false) noexcept {
    if (output_size.x <= 0.0F || output_size.y <= 0.0F || reference_size.x <= 0.0F ||
        reference_size.y <= 0.0F) {
        return RectF{};
    }

    f32 scale = std::min(output_size.x / reference_size.x, output_size.y / reference_size.y);
    if (integer_scale && scale >= 1.0F) {
        scale = std::floor(scale);
    }

    const f32 w = std::round(reference_size.x * scale);
    const f32 h = std::round(reference_size.y * scale);
    const f32 x = std::floor((output_size.x - w) * 0.5F);
    const f32 y = std::floor((output_size.y - h) * 0.5F);
    return RectF{x, y, w, h};
}

/// Maps a point in window/output pixel coordinates into the `reference_size` space of a
/// letterboxed frame computed by `compute_letterboxed_frame`.
/// When `clamp_to_frame` is true, points inside letterbox bars are clamped to `[0, reference_size]`.
[[nodiscard]] inline Vec2 map_output_to_letterboxed_canvas(Vec2 output_point, Vec2 output_size,
                                                           Vec2 reference_size,
                                                           bool integer_scale = false,
                                                           bool clamp_to_frame = true) noexcept {
    const RectF dst = compute_letterboxed_frame(output_size, reference_size, integer_scale);
    if (dst.w <= 0.0F || dst.h <= 0.0F || !std::isfinite(output_point.x) ||
        !std::isfinite(output_point.y)) {
        return Vec2{0.0F, 0.0F};
    }

    f32 u = (output_point.x - dst.x) / dst.w;
    f32 v = (output_point.y - dst.y) / dst.h;
    if (clamp_to_frame) {
        u = std::clamp(u, 0.0F, 1.0F);
        v = std::clamp(v, 0.0F, 1.0F);
    }
    return Vec2{u * reference_size.x, v * reference_size.y};
}

/// WOPE enforces cutout-only transparency (no semi-transparent alpha blending).
enum class TextureAlphaMode : u8 {
    Opaque = 0,
    Cutout = 1
};

/// Sanitizes an RGBA32 pixel buffer for cutout-only rendering:
/// - Opaque: forces every pixel alpha to 255.
/// - Cutout: thresholds alpha at 128 (alpha < 128 -> {0,0,0,0}, else alpha = 255).
[[nodiscard]] inline std::vector<u8> sanitize_texture_alpha_rgba(u32 width, u32 height,
                                                                 const u8* rgba_pixels,
                                                                 TextureAlphaMode mode) {
    if (rgba_pixels == nullptr || width == 0U || height == 0U) {
        return {};
    }

    const usize byte_count =
        static_cast<usize>(width) * static_cast<usize>(height) * 4U;
    std::vector<u8> out(rgba_pixels, rgba_pixels + byte_count);

    for (usize i = 0U; i < byte_count; i += 4U) {
        if (mode == TextureAlphaMode::Opaque) {
            out[i + 3U] = 255U;
        } else {
            if (out[i + 3U] < 128U) {
                out[i + 0U] = 0U;
                out[i + 1U] = 0U;
                out[i + 2U] = 0U;
                out[i + 3U] = 0U;
            } else {
                out[i + 3U] = 255U;
            }
        }
    }

    return out;
}

}  // namespace wope
