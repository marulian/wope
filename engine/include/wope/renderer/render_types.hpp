#pragma once

/**
 * @file render_types.hpp
 * @brief Strongly typed opaque resource handles and 2D rendering primitives.
 */

#include <vector>

#include "wope/core/types.hpp"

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
