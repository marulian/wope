#pragma once

/**
 * @file ui.hpp
 * @brief Immediate-mode pixel UI primitives (panels, centered text, bars, net telemetry badges).
 */

#include <cmath>
#include <span>
#include <string>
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

void draw_shadowed_text(Renderer& renderer, Vec2 pos, std::string_view text, Color color,
                        Color shadow_color = Color{10U, 8U, 16U, 255U}, i32 scale = 1);

void draw_centered_shadowed_text(Renderer& renderer, f32 center_x, f32 y, std::string_view text,
                                 Color color, Color shadow_color = Color{10U, 8U, 16U, 255U},
                                 i32 scale = 1);

void draw_progress_bar(Renderer& renderer, const RectF& rect, f32 ratio, Color fill, Color bg,
                       Color border);

/// Progress bar with optional vertical threshold ticks at normalized positions in (0, 1).
void draw_marked_progress_bar(Renderer& renderer, const RectF& rect, f32 ratio, Color fill,
                              Color bg, Color border, std::span<const f32> markers,
                              Color marker_color);

struct BannerState {
    std::string text{};
    f32 timer{0.0F};
    Color color{250U, 212U, 96U, 255U};

    void show(std::string_view msg, f32 duration_sec, Color accent_color) {
        text = std::string(msg);
        timer = (std::isfinite(duration_sec) && duration_sec > 0.0F) ? duration_sec : 0.0F;
        color = accent_color;
    }

    void update(f32 dt) noexcept {
        if (std::isfinite(dt) && dt > 0.0F && timer > 0.0F) {
            timer = timer > dt ? (timer - dt) : 0.0F;
        }
    }

    void clear() noexcept {
        text.clear();
        timer = 0.0F;
    }

    [[nodiscard]] bool active() const noexcept { return timer > 0.0F && !text.empty(); }
};

void draw_banner(Renderer& renderer, const BannerState& banner, f32 center_x, f32 y,
                 f32 max_width, Color bg_color, Color shadow_color = Color{10U, 8U, 16U, 255U});

void draw_net_telemetry_badge(Renderer& renderer, Vec2 pos, u32 rtt_ms, u32 rollbacks, u32 desyncs,
                              Color ok_color, Color warn_color, Color bg_color);

void draw_border_flash(Renderer& renderer, const RectF& rect, f32 thickness, Color color);

}  // namespace wope::ui
