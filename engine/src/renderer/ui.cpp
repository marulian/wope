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

void draw_shadowed_text(Renderer& renderer, Vec2 pos, std::string_view text, Color color,
                        Color shadow_color, i32 scale) {
    draw_pixel_text(renderer, {pos.x + 1.0F, pos.y + 1.0F}, text, shadow_color, scale);
    draw_pixel_text(renderer, pos, text, color, scale);
}

void draw_centered_shadowed_text(Renderer& renderer, f32 center_x, f32 y, std::string_view text,
                                 Color color, Color shadow_color, i32 scale) {
    const Vec2 sz = measure_pixel_text(text, scale);
    draw_shadowed_text(renderer, {std::round(center_x - sz.x * 0.5F), std::round(y)}, text, color,
                       shadow_color, scale);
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

void draw_marked_progress_bar(Renderer& renderer, const RectF& rect, f32 ratio, Color fill,
                              Color bg, Color border, std::span<const f32> markers,
                              Color marker_color) {
    draw_progress_bar(renderer, rect, ratio, fill, bg, border);
    if (!std::isfinite(rect.x) || !std::isfinite(rect.y) || !std::isfinite(rect.w) ||
        !std::isfinite(rect.h)) {
        return;
    }
    const f32 inner_w = std::max(0.0F, rect.w - 2.0F);
    const f32 inner_h = std::max(0.0F, rect.h - 2.0F);
    if (inner_w <= 2.0F || inner_h <= 0.0F) {
        return;
    }
    const f32 min_mx = rect.x + 1.0F;
    const f32 max_mx = rect.x + rect.w - 2.0F;
    for (f32 m : markers) {
        if (!std::isfinite(m) || m <= 0.0F || m >= 1.0F) {
            continue;
        }
        const f32 mx = std::clamp(std::round(min_mx + inner_w * m), min_mx, max_mx);
        renderer.draw_rect_filled({mx, rect.y + 1.0F, 1.0F, inner_h}, marker_color);
    }
}

void draw_banner(Renderer& renderer, const BannerState& banner, f32 center_x, f32 y,
                 f32 max_width, Color bg_color, Color shadow_color) {
    if (!banner.active() || !std::isfinite(center_x) || !std::isfinite(y) ||
        !std::isfinite(max_width) || max_width <= 4.0F) {
        return;
    }
    const f32 inner_max = std::max(0.0F, max_width - 8.0F);
    const Vec2 raw_sz = measure_pixel_text(banner.text, 1);
    std::string truncated{};
    std::string_view display_text = banner.text;
    Vec2 text_sz = raw_sz;

    if (raw_sz.x > inner_max) {
        const usize max_chars =
            inner_max >= 3.0F ? static_cast<usize>(std::floor((inner_max + 1.0F) / 4.0F)) : 0U;
        if (max_chars == 0U) {
            display_text = {};
        } else if (max_chars <= 3U || banner.text.size() <= max_chars) {
            display_text = std::string_view(banner.text).substr(0U, max_chars);
        } else {
            truncated.assign(banner.text, 0U, max_chars - 3U);
            truncated.append("...");
            display_text = truncated;
        }
        text_sz = measure_pixel_text(display_text, 1);
    }

    const f32 pw = std::min(max_width, text_sz.x + 18.0F);
    const f32 px = std::round(center_x - pw * 0.5F);
    const f32 py = std::round(y);
    draw_panel(renderer, RectF{px, py, pw, 15.0F}, bg_color, banner.color);
    if (!display_text.empty()) {
        draw_centered_shadowed_text(renderer, center_x, py + 5.0F, display_text, banner.color,
                                    shadow_color, 1);
    }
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
