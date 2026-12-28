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
namespace net {
class OnlineController;
}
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

/// Renders a compact auto-sized FPS + frame-pacing mode badge (`120FPS 120`, `---FPS VSYNC`, etc.).
void draw_fps_badge(Renderer& renderer, Vec2 pos, u32 fps, std::string_view mode_label,
                    Color bg_color, Color border_color, Color text_color);

struct LobbyOverlayConfig {
    RectF panel_rect{24.0F, 32.0F, 240.0F, 180.0F};
    std::string_view title{"ONLINE MULTIPLAYER LOBBY"};
    std::string_view subtitle{};
    u32 slot_count{4U};
    std::span<const Color> slot_accent_colors{};
    std::string_view occupied_label{"PLAYER"};
    std::string_view empty_label{"OPEN SLOT"};
    std::string_view host_hint_line1{"SPACE: READY"};
    std::string_view host_hint_line2{"ENTER: START   ESC: LEAVE"};
    std::string_view guest_hint_line1{"SPACE: TOGGLE READY"};
    std::string_view guest_hint_line2{"ESC: LEAVE ROOM"};
    Color panel_bg{8U, 10U, 14U, 255U};
    Color panel_border{66U, 198U, 252U, 255U};
    Color header_bg{144U, 28U, 22U, 255U};
    Color title_color{248U, 248U, 252U, 255U};
    Color room_color{238U, 174U, 46U, 255U};
    Color subtitle_color{66U, 198U, 252U, 255U};
    Color row_bg{18U, 20U, 26U, 255U};
    Color row_alt_bg{18U, 20U, 26U, 255U};
    Color row_self_bg{18U, 38U, 54U, 255U};
    Color row_border{126U, 134U, 148U, 255U};
    Color text_color{248U, 248U, 252U, 255U};
    Color self_text_color{66U, 198U, 252U, 255U};
    Color muted_text_color{126U, 134U, 148U, 255U};
    Color host_badge_color{238U, 174U, 46U, 255U};
    Color ready_color{88U, 218U, 94U, 255U};
    Color wait_color{238U, 174U, 46U, 255U};
    Color hint_primary_color{255U, 228U, 152U, 255U};
    Color hint_secondary_color{238U, 174U, 46U, 255U};
};

/// Renders a standardized online multiplayer lobby overlay (room code, status, player roster, hints).
void draw_multiplayer_lobby(Renderer& renderer, const net::OnlineController& online,
                            const LobbyOverlayConfig& config);

void draw_border_flash(Renderer& renderer, const RectF& rect, f32 thickness, Color color);

}  // namespace wope::ui
