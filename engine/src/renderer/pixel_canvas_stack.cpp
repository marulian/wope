#include "wope/renderer/pixel_canvas_stack.hpp"

#include "wope/core/log.hpp"
#include "wope/renderer/renderer.hpp"

namespace wope {

bool PixelCanvasStack::initialize(Renderer& renderer, const PixelCanvasStackConfig& config) {
    shutdown(renderer);
    config_ = config;

    if (config_.world_width > 0U && config_.world_height > 0U) {
        world_canvas_ = renderer.create_render_target(
            config_.world_width, config_.world_height, config_.world_scale_mode,
            TextureAlphaMode::Opaque);
        if (!world_canvas_.valid()) {
            Log::write(LogLevel::Error, "PixelCanvasStack", "Failed to create world render target");
            shutdown(renderer);
            return false;
        }
    }

    if (config_.hud_width > 0U && config_.hud_height > 0U) {
        hud_canvas_ = renderer.create_render_target(
            config_.hud_width, config_.hud_height, config_.hud_scale_mode,
            TextureAlphaMode::Opaque);
        if (!hud_canvas_.valid()) {
            Log::write(LogLevel::Error, "PixelCanvasStack", "Failed to create HUD render target");
            shutdown(renderer);
            return false;
        }
    }

    if (config_.ui_width > 0U && config_.ui_height > 0U) {
        ui_canvas_ = renderer.create_render_target(
            config_.ui_width, config_.ui_height, config_.ui_scale_mode,
            TextureAlphaMode::Cutout);
        if (!ui_canvas_.valid()) {
            Log::write(LogLevel::Error, "PixelCanvasStack", "Failed to create UI render target");
            shutdown(renderer);
            return false;
        }
    }

    if (config_.screen_width > 0U && config_.screen_height > 0U) {
        screen_canvas_ = renderer.create_render_target(
            config_.screen_width, config_.screen_height, config_.screen_scale_mode,
            TextureAlphaMode::Opaque);
        if (!screen_canvas_.valid()) {
            Log::write(LogLevel::Error, "PixelCanvasStack", "Failed to create screen render target");
            shutdown(renderer);
            return false;
        }
    }

    return true;
}

void PixelCanvasStack::shutdown(Renderer& renderer) noexcept {
    if (world_canvas_.valid()) {
        renderer.destroy_texture(world_canvas_);
        world_canvas_ = {};
    }
    if (hud_canvas_.valid()) {
        renderer.destroy_texture(hud_canvas_);
        hud_canvas_ = {};
    }
    if (ui_canvas_.valid()) {
        renderer.destroy_texture(ui_canvas_);
        ui_canvas_ = {};
    }
    if (screen_canvas_.valid()) {
        renderer.destroy_texture(screen_canvas_);
        screen_canvas_ = {};
    }
    config_ = {};
}

bool PixelCanvasStack::begin_world(Renderer& renderer, Color clear_color) const {
    if (!world_canvas_.valid()) {
        return false;
    }
    renderer.set_render_target(world_canvas_);
    renderer.clear(clear_color);
    return true;
}

bool PixelCanvasStack::begin_hud(Renderer& renderer) const {
    if (!hud_canvas_.valid()) {
        return false;
    }
    renderer.set_render_target(hud_canvas_);
    return true;
}

bool PixelCanvasStack::begin_hud(Renderer& renderer, Color clear_color) const {
    if (!hud_canvas_.valid()) {
        return false;
    }
    renderer.set_render_target(hud_canvas_);
    renderer.clear(clear_color);
    return true;
}

bool PixelCanvasStack::begin_ui(Renderer& renderer, Color clear_color) const {
    if (!ui_canvas_.valid()) {
        return false;
    }
    renderer.set_render_target(ui_canvas_);
    renderer.clear(clear_color);
    return true;
}

bool PixelCanvasStack::begin_screen(Renderer& renderer, Color clear_color) const {
    if (!screen_canvas_.valid()) {
        return false;
    }
    renderer.set_render_target(screen_canvas_);
    renderer.clear(clear_color);
    return true;
}

void PixelCanvasStack::blit_world(Renderer& renderer, const RectF& src, const RectF& dst) const {
    if (world_canvas_.valid()) {
        renderer.draw_texture(world_canvas_, src, dst);
    }
}

void PixelCanvasStack::blit_hud(Renderer& renderer, const RectF& dst) const {
    if (hud_canvas_.valid()) {
        renderer.draw_texture(
            hud_canvas_,
            RectF{0.0F, 0.0F, static_cast<f32>(config_.hud_width),
                  static_cast<f32>(config_.hud_height)},
            dst);
    }
}

void PixelCanvasStack::blit_ui(Renderer& renderer, const RectF& dst) const {
    if (ui_canvas_.valid()) {
        renderer.draw_texture(
            ui_canvas_,
            RectF{0.0F, 0.0F, static_cast<f32>(config_.ui_width),
                  static_cast<f32>(config_.ui_height)},
            dst);
    }
}

void PixelCanvasStack::present_letterboxed(Renderer& renderer, Color letterbox_color,
                                           bool integer_scale) const {
    renderer.set_render_target({});
    renderer.clear(letterbox_color);
    if (!screen_canvas_.valid()) {
        return;
    }
    const f32 sw = static_cast<f32>(config_.screen_width);
    const f32 sh = static_cast<f32>(config_.screen_height);
    const RectF dst = compute_letterboxed_frame(renderer.output_size(), {sw, sh}, integer_scale);
    renderer.draw_texture(screen_canvas_, RectF{0.0F, 0.0F, sw, sh}, dst);
}

Vec2 PixelCanvasStack::map_output_to_screen(Vec2 output_point, Vec2 output_size,
                                            bool integer_scale,
                                            bool clamp_to_frame) const noexcept {
    return map_output_to_letterboxed_canvas(
        output_point, output_size,
        Vec2{static_cast<f32>(config_.screen_width), static_cast<f32>(config_.screen_height)},
        integer_scale, clamp_to_frame);
}

}  // namespace wope
