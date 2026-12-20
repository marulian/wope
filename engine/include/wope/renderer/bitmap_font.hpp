#pragma once

/**
 * @file bitmap_font.hpp
 * @brief Compact 3x5 pixel bitmap font renderer over wope::Renderer.
 */

#include <string_view>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {

class Renderer;

void draw_pixel_text(Renderer& renderer, Vec2 pos, std::string_view text, Color color,
                     i32 scale = 1);

[[nodiscard]] Vec2 measure_pixel_text(std::string_view text, i32 scale = 1) noexcept;

}  // namespace wope
