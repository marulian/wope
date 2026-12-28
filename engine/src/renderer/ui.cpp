#include "wope/renderer/ui.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "wope/net/online_controller.hpp"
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

void draw_fps_badge(Renderer& renderer, Vec2 pos, u32 fps, std::string_view mode_label,
                    Color bg_color, Color border_color, Color text_color) {
    if (!std::isfinite(pos.x) || !std::isfinite(pos.y)) {
        return;
    }
    char buf[48]{};
    const int label_len = static_cast<int>(std::min<usize>(mode_label.size(), 16U));
    if (fps > 0U) {
        if (label_len > 0) {
            std::snprintf(buf, sizeof(buf), "%3uFPS %.*s", fps, label_len, mode_label.data());
        } else {
            std::snprintf(buf, sizeof(buf), "%3uFPS", fps);
        }
    } else {
        if (label_len > 0) {
            std::snprintf(buf, sizeof(buf), "---FPS %.*s", label_len, mode_label.data());
        } else {
            std::snprintf(buf, sizeof(buf), "---FPS");
        }
    }
    const Vec2 sz = measure_pixel_text(buf, 1);
    draw_panel(renderer, {pos.x, pos.y, sz.x + 8.0F, 13.0F}, bg_color, border_color);
    draw_pixel_text(renderer, {pos.x + 4.0F, pos.y + 3.0F}, buf, text_color, 1);
}

void draw_multiplayer_lobby(Renderer& renderer, const net::OnlineController& online,
                            const LobbyOverlayConfig& config) {
    const RectF r = config.panel_rect;
    if (!std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(r.w) || !std::isfinite(r.h) ||
        r.w < 120.0F || r.h < 96.0F) {
        return;
    }

    const f32 cx = std::round(r.x + r.w * 0.5F);
    const bool tall_panel = (r.h >= 200.0F);
    const f32 header_h = tall_panel ? 20.0F : 16.0F;

    draw_panel(renderer, r, config.panel_bg, config.panel_border);
    renderer.draw_rect_filled({r.x + 1.0F, r.y + 1.0F, r.w - 2.0F, header_h}, config.header_bg);
    const f32 title_y = r.y + 1.0F + std::round((header_h - 5.0F) * 0.5F);
    draw_centered_text(renderer, cx, title_y, config.title, config.title_color, 1);

    const auto* sess = online.session();
    const bool is_host = online.is_host();
    const std::string room_str =
        sess != nullptr ? net::OnlineController::sanitize_room_code(sess->room_code())
                        : std::string("----");
    const char* status_lbl =
        sess != nullptr ? net::session_state_label(sess->state()) : "IDLE";

    const f32 room_y = r.y + header_h + (tall_panel ? 10.0F : 7.0F);
    char room_buf[64]{};
    std::snprintf(room_buf, sizeof(room_buf), "ROOM: %s  %s", room_str.c_str(), status_lbl);
    draw_centered_text(renderer, cx, room_y, room_buf, config.room_color, 1);

    f32 rows_top = room_y + 13.0F;
    if (!config.subtitle.empty()) {
        const f32 sub_y = room_y + (tall_panel ? 14.0F : 12.0F);
        draw_centered_text(renderer, cx, sub_y, config.subtitle, config.subtitle_color, 1);
        rows_top = sub_y + (tall_panel ? 18.0F : 13.0F);
    }

    const std::string_view hint1 = is_host ? config.host_hint_line1 : config.guest_hint_line1;
    const std::string_view hint2 = is_host ? config.host_hint_line2 : config.guest_hint_line2;
    const bool has_hint2 = !hint2.empty();
    const f32 footer_h = has_hint2 ? (tall_panel ? 48.0F : 36.0F) : 22.0F;
    const f32 rows_avail = std::max(16.0F, (r.y + r.h - footer_h) - rows_top);

    u32 slot_count = std::clamp(config.slot_count, 1U, net::kMaxSupportedPlayers);
    f32 pitch = std::min(24.0F, std::floor(rows_avail / static_cast<f32>(slot_count)));
    if (pitch < 9.0F) {
        pitch = 9.0F;
        slot_count = std::min(slot_count, std::max(1U, static_cast<u32>(std::floor(rows_avail / 9.0F))));
    }
    const f32 row_gap = (pitch >= 19.0F) ? 4.0F : ((pitch >= 12.0F) ? 3.0F : 1.0F);
    const f32 row_h = std::max(8.0F, std::min(18.0F, pitch - row_gap));
    const f32 pad_x = (r.w >= 240.0F) ? 14.0F : 10.0F;
    const f32 row_x = r.x + pad_x;
    const f32 row_w = std::max(80.0F, r.w - pad_x * 2.0F);
    const f32 text_off_y = std::max(1.0F, std::round((row_h - 5.0F) * 0.5F));

    static constexpr std::array<Color, 8> kDefaultSlotAccents = {{
        {238U, 174U, 46U, 255U},
        {88U, 218U, 94U, 255U},
        {66U, 198U, 252U, 255U},
        {228U, 88U, 174U, 255U},
        {252U, 152U, 56U, 255U},
        {178U, 134U, 252U, 255U},
        {226U, 58U, 42U, 255U},
        {212U, 218U, 226U, 255U},
    }};

    const f32 ready_col_w = measure_pixel_text("READY", 1).x;
    const f32 host_w = measure_pixel_text("HOST", 1).x;
    const f32 host_x = std::round(row_x + row_w - 6.0F - ready_col_w - 10.0F - host_w);
    const u32 local_slot = online.local_slot();

    for (u32 i = 0U; i < slot_count; ++i) {
        const f32 ry = rows_top + static_cast<f32>(i) * pitch;
        const bool occupied = sess != nullptr && sess->members()[i].occupied;
        const bool ready = occupied && sess->members()[i].ready;
        const bool member_host = occupied && sess->members()[i].is_host;
        const bool is_you = occupied && (i == local_slot);

        const Color bg =
            is_you ? config.row_self_bg : (((i & 1U) == 0U) ? config.row_bg : config.row_alt_bg);
        draw_panel(renderer, {row_x, ry, row_w, row_h}, bg,
                   is_you ? config.panel_border : config.row_border);

        const Color accent =
            i < config.slot_accent_colors.size()
                ? config.slot_accent_colors[i]
                : kDefaultSlotAccents[static_cast<usize>(i) % kDefaultSlotAccents.size()];
        const f32 stripe_pad = (row_h >= 11.0F) ? 3.0F : 2.0F;
        renderer.draw_rect_filled(
            {row_x + 3.0F, ry + stripe_pad, 3.0F, std::max(3.0F, row_h - stripe_pad * 2.0F)},
            accent);

        const std::string_view label =
            occupied ? (is_you ? std::string_view{"YOU"} : config.occupied_label)
                     : config.empty_label;
        const int label_len = static_cast<int>(std::min<usize>(label.size(), 32U));
        const char* label_ptr = label.empty() ? "" : label.data();
        char slot_buf[48]{};
        std::snprintf(slot_buf, sizeof(slot_buf), "P%u %.*s", i + 1U, label_len, label_ptr);
        const Color label_col =
            occupied ? (is_you ? config.self_text_color : config.text_color)
                     : config.muted_text_color;
        draw_pixel_text(renderer, {row_x + 10.0F, ry + text_off_y}, slot_buf, label_col, 1);

        if (member_host) {
            draw_pixel_text(renderer, {host_x, ry + text_off_y}, "HOST", config.host_badge_color,
                            1);
        }

        const char* ready_lbl = occupied ? (ready ? "READY" : "WAIT") : "OPEN";
        const Color ready_col =
            occupied ? (ready ? config.ready_color : config.wait_color) : config.muted_text_color;
        const f32 ready_x =
            std::round(row_x + row_w - 6.0F - measure_pixel_text(ready_lbl, 1).x);
        draw_pixel_text(renderer, {ready_x, ry + text_off_y}, ready_lbl, ready_col, 1);
    }

    if (has_hint2) {
        const f32 y2 = r.y + r.h - (tall_panel ? 24.0F : 18.0F);
        const f32 y1 = y2 - (tall_panel ? 16.0F : 13.0F);
        if (!hint1.empty()) {
            draw_centered_text(renderer, cx, y1, hint1, config.hint_primary_color, 1);
        }
        draw_centered_text(renderer, cx, y2, hint2, config.hint_secondary_color, 1);
    } else if (!hint1.empty()) {
        const f32 y1 = r.y + r.h - 14.0F;
        draw_centered_text(renderer, cx, y1, hint1, config.hint_secondary_color, 1);
    }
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
