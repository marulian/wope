#pragma once

/**
 * @file ui.hpp
 * @brief Immediate-mode pixel UI primitives (panels, centered text, bars, net telemetry badges).
 */

#include <string_view>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {
class Renderer;
}  // namespace wope

namespace wope::ui {

void draw_panel(Renderer& renderer, const RectF& rect, Color fill, Color border);

void draw_centered_text(Renderer& renderer, f32 center_x, f32 y, std::string_view text, Color color,
                        i32 scale = 1);

void draw_progress_bar(Renderer& renderer, const RectF& rect, f32 ratio, Color fill, Color bg,
                       Color border);

void draw_net_telemetry_badge(Renderer& renderer, Vec2 pos, u32 rtt_ms, u32 rollbacks, u32 desyncs,
                              Color ok_color, Color warn_color, Color bg_color);

void draw_border_flash(Renderer& renderer, const RectF& rect, f32 thickness, Color color);

}  // namespace wope::ui
