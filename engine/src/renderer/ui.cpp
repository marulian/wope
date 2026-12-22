#include "wope/renderer/ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "wope/renderer/bitmap_font.hpp"
#include "wope/renderer/renderer.hpp"

namespace wope::ui {

void draw_panel(Renderer& renderer, const RectF& rect, Color fill, Color border) {
    renderer.draw_rect_filled(rect, fill);
    renderer.draw_rect_outline(rect, border);
}

void draw_centered_text(Renderer& renderer, f32 center_x, f32 y, std::string_view text, Color color,
                        i32 scale) {
    const Vec2 sz = measure_pixel_text(text, scale);
    draw_pixel_text(renderer, {std::round(center_x - sz.x * 0.5F), y}, text, color, scale);
}

void draw_progress_bar(Renderer& renderer, const RectF& rect, f32 ratio, Color fill, Color bg,
                       Color border) {
    renderer.draw_rect_filled(rect, bg);
    const f32 inner_w = std::max(0.0F, rect.w - 2.0F);
    const f32 inner_h = std::max(0.0F, rect.h - 2.0F);
    const f32 fill_w = std::round(std::clamp(ratio, 0.0F, 1.0F) * inner_w);
    if (fill_w > 0.0F && inner_h > 0.0F) {
        renderer.draw_rect_filled({rect.x + 1.0F, rect.y + 1.0F, fill_w, inner_h}, fill);
    }
    renderer.draw_rect_outline(rect, border);
}

void draw_net_telemetry_badge(Renderer& renderer, Vec2 pos, u32 rtt_ms, u32 rollbacks, u32 desyncs,
                              Color ok_color, Color warn_color, Color bg_color) {
    char net_buf[48]{};
    std::snprintf(net_buf, sizeof(net_buf), "NET %uMS RB:%u D:%u", rtt_ms, rollbacks, desyncs);
    const Color accent = desyncs > 0U ? warn_color : ok_color;
    const Vec2 sz = measure_pixel_text(net_buf, 1);
    draw_panel(renderer, {pos.x, pos.y, sz.x + 8.0F, 11.0F}, bg_color, accent);
    draw_pixel_text(renderer, {pos.x + 4.0F, pos.y + 3.0F}, net_buf, accent, 1);
}

void draw_border_flash(Renderer& renderer, const RectF& rect, f32 thickness, Color color) {
    if (thickness <= 0.0F || rect.w <= 0.0F || rect.h <= 0.0F) {
        return;
    }
    const f32 t = std::min({thickness, rect.w * 0.5F, rect.h * 0.5F});
    renderer.draw_rect_filled({rect.x, rect.y, rect.w, t}, color);
    renderer.draw_rect_filled({rect.x, rect.y + rect.h - t, rect.w, t}, color);
    renderer.draw_rect_filled({rect.x, rect.y, t, rect.h}, color);
    renderer.draw_rect_filled({rect.x + rect.w - t, rect.y, t, rect.h}, color);
}

}  // namespace wope::ui
