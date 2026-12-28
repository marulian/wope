#include "wope/renderer/renderer.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <vector>

#include "wope/core/log.hpp"
#include "wope/platform/window.hpp"

namespace wope {

struct Renderer::Impl {
    struct TextureRecord {
        SDL_Texture* texture{nullptr};
        u32 width{0U};
        u32 height{0U};
        TextureAlphaMode alpha_mode{TextureAlphaMode::Opaque};
        bool streaming{false};
    };

    SDL_Renderer* renderer{nullptr};
    std::unordered_map<u32, TextureRecord> textures{};
    u32 next_texture_id{1};
    VSyncMode vsync_mode{VSyncMode::Enabled};
};

namespace {

[[nodiscard]] VSyncMode initial_vsync_mode_from_config(const RendererConfig& config) noexcept {
    if (config.adaptive_vsync) {
        return VSyncMode::Adaptive;
    }
    return config.vsync ? VSyncMode::Enabled : VSyncMode::Disabled;
}

}  // namespace

Renderer::Renderer(RendererConfig config)
    : impl_(std::make_unique<Impl>()), config_(config) {
    impl_->vsync_mode = initial_vsync_mode_from_config(config_);
}

Renderer::~Renderer() {
    shutdown();
}

bool Renderer::initialize(Window& window) {
    if (impl_ == nullptr) {
        impl_ = std::make_unique<Impl>();
        impl_->vsync_mode = initial_vsync_mode_from_config(config_);
    }

    auto* sdl_window = static_cast<SDL_Window*>(window.native_handle());
    if (sdl_window == nullptr) {
        Log::write(LogLevel::Error, "Renderer", "Cannot initialize renderer with null window");
        return false;
    }

    impl_->renderer = SDL_CreateRenderer(sdl_window, nullptr);
    if (impl_->renderer == nullptr) {
        Log::write(LogLevel::Critical, "Renderer", SDL_GetError());
        return false;
    }

    (void)set_vsync(impl_->vsync_mode);

    if (config_.logical_width > 0U && config_.logical_height > 0U) {
        const SDL_RendererLogicalPresentation mode = config_.integer_scale
            ? SDL_LOGICAL_PRESENTATION_INTEGER_SCALE
            : SDL_LOGICAL_PRESENTATION_LETTERBOX;
        if (!SDL_SetRenderLogicalPresentation(impl_->renderer,
                                              static_cast<int>(config_.logical_width),
                                              static_cast<int>(config_.logical_height), mode)) {
            Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
        }
    }

    return true;
}

void Renderer::shutdown() {
    if (impl_ == nullptr) {
        return;
    }

    if (impl_->renderer != nullptr) {
        SDL_SetRenderTarget(impl_->renderer, nullptr);
    }

    for (auto& [id, rec] : impl_->textures) {
        if (rec.texture != nullptr) {
            SDL_DestroyTexture(rec.texture);
        }
    }
    impl_->textures.clear();

    if (impl_->renderer != nullptr) {
        SDL_DestroyRenderer(impl_->renderer);
        impl_->renderer = nullptr;
    }
}

bool Renderer::set_vsync(VSyncMode mode) noexcept {
    const int requested = static_cast<int>(mode);
    if (impl_ == nullptr) {
        config_.vsync = (mode != VSyncMode::Disabled);
        config_.adaptive_vsync = (mode == VSyncMode::Adaptive);
        return false;
    }

    if (impl_->renderer == nullptr) {
        impl_->vsync_mode = mode;
        config_.vsync = (mode != VSyncMode::Disabled);
        config_.adaptive_vsync = (mode == VSyncMode::Adaptive);
        return false;
    }

    if (SDL_SetRenderVSync(impl_->renderer, requested)) {
        impl_->vsync_mode = mode;
        config_.vsync = (mode != VSyncMode::Disabled);
        config_.adaptive_vsync = (mode == VSyncMode::Adaptive);
        return true;
    }

    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[Renderer] SDL_SetRenderVSync(%d) failed: %s",
                requested, SDL_GetError());

    if (mode == VSyncMode::Adaptive) {
        if (SDL_SetRenderVSync(impl_->renderer, 1)) {
            impl_->vsync_mode = VSyncMode::Enabled;
            config_.vsync = true;
            config_.adaptive_vsync = false;
            return true;
        }
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "[Renderer] Adaptive VSync fallback SDL_SetRenderVSync(1) failed: %s",
                    SDL_GetError());
    }

    return false;
}

VSyncMode Renderer::vsync_mode() const noexcept {
    if (impl_ != nullptr) {
        return impl_->vsync_mode;
    }
    return initial_vsync_mode_from_config(config_);
}

void Renderer::set_clear_color(Color color) noexcept {
    config_.clear_color = color;
}

void Renderer::clear(Color color) {
    if (impl_ == nullptr || impl_->renderer == nullptr) {
        return;
    }

    SDL_SetRenderDrawBlendMode(impl_->renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(impl_->renderer, color.r, color.g, color.b, color.a);
    SDL_RenderClear(impl_->renderer);
}

void Renderer::begin_frame() {
    clear(config_.clear_color);
}

void Renderer::end_frame() {
    if (impl_ == nullptr || impl_->renderer == nullptr) {
        return;
    }

    SDL_RenderPresent(impl_->renderer);
}

TextureHandle Renderer::create_texture_rgba(u32 width, u32 height, const u8* rgba_pixels,
                                            TextureAlphaMode alpha_mode) {
    if (impl_ == nullptr || impl_->renderer == nullptr || rgba_pixels == nullptr || width == 0U ||
        height == 0U) {
        return TextureHandle{};
    }

    const auto sanitized = sanitize_texture_alpha_rgba(width, height, rgba_pixels, alpha_mode);
    if (sanitized.empty()) {
        return TextureHandle{};
    }

    SDL_Texture* texture = SDL_CreateTexture(impl_->renderer, SDL_PIXELFORMAT_RGBA32,
                                             SDL_TEXTUREACCESS_STATIC, static_cast<int>(width),
                                             static_cast<int>(height));
    if (texture == nullptr) {
        Log::write(LogLevel::Error, "Renderer", SDL_GetError());
        return TextureHandle{};
    }

    if (!SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST)) {
        Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
    }
    const SDL_BlendMode blend_mode =
        (alpha_mode == TextureAlphaMode::Opaque) ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND;
    if (!SDL_SetTextureBlendMode(texture, blend_mode)) {
        Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
    }

    const int pitch = static_cast<int>(width * 4U);
    if (!SDL_UpdateTexture(texture, nullptr, sanitized.data(), pitch)) {
        Log::write(LogLevel::Error, "Renderer", SDL_GetError());
        SDL_DestroyTexture(texture);
        return TextureHandle{};
    }

    const u32 id = impl_->next_texture_id++;
    impl_->textures.emplace(id, Impl::TextureRecord{
                                    .texture = texture,
                                    .width = width,
                                    .height = height,
                                    .alpha_mode = alpha_mode,
                                    .streaming = false,
                                });
    return TextureHandle{id};
}

TextureHandle Renderer::create_streaming_texture_rgba(u32 width, u32 height, ScaleMode scale_mode,
                                                     TextureAlphaMode alpha_mode) {
    if (impl_ == nullptr || impl_->renderer == nullptr || width == 0U || height == 0U ||
        width > static_cast<u32>(std::numeric_limits<int>::max() / 4) ||
        height > static_cast<u32>(std::numeric_limits<int>::max())) {
        return TextureHandle{};
    }

    SDL_Texture* texture = SDL_CreateTexture(impl_->renderer, SDL_PIXELFORMAT_RGBA32,
                                             SDL_TEXTUREACCESS_STREAMING, static_cast<int>(width),
                                             static_cast<int>(height));
    if (texture == nullptr) {
        Log::write(LogLevel::Error, "Renderer", SDL_GetError());
        return TextureHandle{};
    }

    const SDL_ScaleMode sdl_scale =
        (scale_mode == ScaleMode::PixelArt) ? SDL_SCALEMODE_PIXELART : SDL_SCALEMODE_NEAREST;
    if (!SDL_SetTextureScaleMode(texture, sdl_scale)) {
        Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
    }
    const SDL_BlendMode blend_mode =
        (alpha_mode == TextureAlphaMode::Opaque) ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND;
    if (!SDL_SetTextureBlendMode(texture, blend_mode)) {
        Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
    }

    const u32 id = impl_->next_texture_id++;
    impl_->textures.emplace(id, Impl::TextureRecord{
                                    .texture = texture,
                                    .width = width,
                                    .height = height,
                                    .alpha_mode = alpha_mode,
                                    .streaming = true,
                                });
    return TextureHandle{id};
}

bool Renderer::update_texture_rgba(TextureHandle handle, u32 width, u32 height,
                                   const u8* rgba_pixels, TextureAlphaMode alpha_mode) {
    if (!handle.valid() || impl_ == nullptr || impl_->renderer == nullptr ||
        rgba_pixels == nullptr || width == 0U || height == 0U ||
        width > static_cast<u32>(std::numeric_limits<int>::max() / 4)) {
        return false;
    }

    const auto it = impl_->textures.find(handle.id);
    if (it == impl_->textures.end() || it->second.texture == nullptr || !it->second.streaming) {
        return false;
    }

    const Impl::TextureRecord& rec = it->second;
    if (width != rec.width || height != rec.height) {
        Log::write(LogLevel::Error, "Renderer",
                   "update_texture_rgba dimension mismatch with allocated streaming texture");
        return false;
    }

    // Never relax a Cutout texture to Opaque; always sanitize if either the texture or request uses Cutout.
    const TextureAlphaMode effective_mode =
        (rec.alpha_mode == TextureAlphaMode::Cutout || alpha_mode == TextureAlphaMode::Cutout)
            ? TextureAlphaMode::Cutout
            : TextureAlphaMode::Opaque;

    const int pitch = static_cast<int>(width * 4U);
    if (effective_mode == TextureAlphaMode::Opaque) {
        // Opaque streaming textures use SDL_BLENDMODE_NONE (alpha ignored by GPU), avoiding a full-frame copy.
        if (!SDL_UpdateTexture(rec.texture, nullptr, rgba_pixels, pitch)) {
            Log::write(LogLevel::Error, "Renderer", SDL_GetError());
            return false;
        }
        return true;
    }

    const auto sanitized = sanitize_texture_alpha_rgba(width, height, rgba_pixels, effective_mode);
    if (sanitized.empty()) {
        return false;
    }
    if (!SDL_UpdateTexture(rec.texture, nullptr, sanitized.data(), pitch)) {
        Log::write(LogLevel::Error, "Renderer", SDL_GetError());
        return false;
    }
    return true;
}

TextureHandle Renderer::create_render_target(u32 width, u32 height, ScaleMode scale_mode,
                                             TextureAlphaMode alpha_mode) {
    if (impl_ == nullptr || impl_->renderer == nullptr || width == 0U || height == 0U) {
        return TextureHandle{};
    }

    SDL_Texture* texture = SDL_CreateTexture(impl_->renderer, SDL_PIXELFORMAT_RGBA32,
                                             SDL_TEXTUREACCESS_TARGET, static_cast<int>(width),
                                             static_cast<int>(height));
    if (texture == nullptr) {
        Log::write(LogLevel::Error, "Renderer", SDL_GetError());
        return TextureHandle{};
    }

    const SDL_ScaleMode sdl_scale =
        (scale_mode == ScaleMode::PixelArt) ? SDL_SCALEMODE_PIXELART : SDL_SCALEMODE_NEAREST;
    if (!SDL_SetTextureScaleMode(texture, sdl_scale)) {
        Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
    }
    const SDL_BlendMode blend_mode =
        (alpha_mode == TextureAlphaMode::Opaque) ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND;
    if (!SDL_SetTextureBlendMode(texture, blend_mode)) {
        Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
    }

    const u32 id = impl_->next_texture_id++;
    impl_->textures.emplace(id, Impl::TextureRecord{
                                    .texture = texture,
                                    .width = width,
                                    .height = height,
                                    .alpha_mode = alpha_mode,
                                    .streaming = false,
                                });
    return TextureHandle{id};
}

void Renderer::set_render_target(TextureHandle target) {
    if (impl_ == nullptr || impl_->renderer == nullptr) {
        return;
    }

    if (!target.valid()) {
        if (!SDL_SetRenderTarget(impl_->renderer, nullptr)) {
            Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
        }
        return;
    }

    const auto it = impl_->textures.find(target.id);
    if (it != impl_->textures.end() && it->second.texture != nullptr) {
        if (!SDL_SetRenderTarget(impl_->renderer, it->second.texture)) {
            Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
        }
    }
}

Vec2 Renderer::output_size() const noexcept {
    if (impl_ == nullptr || impl_->renderer == nullptr) {
        return Vec2{0.0F, 0.0F};
    }

    int w = 0;
    int h = 0;
    if (!SDL_GetCurrentRenderOutputSize(impl_->renderer, &w, &h)) {
        return Vec2{0.0F, 0.0F};
    }
    return Vec2{static_cast<f32>(w), static_cast<f32>(h)};
}

void Renderer::destroy_texture(TextureHandle handle) {
    if (!handle.valid() || impl_ == nullptr) {
        return;
    }

    const auto it = impl_->textures.find(handle.id);
    if (it != impl_->textures.end()) {
        if (it->second.texture != nullptr) {
            SDL_DestroyTexture(it->second.texture);
        }
        impl_->textures.erase(it);
    }
}

void Renderer::draw_texture(TextureHandle texture, const RectF& src, const RectF& dst,
                            FlipMode flip) {
    if (!texture.valid() || impl_ == nullptr || impl_->renderer == nullptr) {
        return;
    }

    const auto it = impl_->textures.find(texture.id);
    if (it == impl_->textures.end() || it->second.texture == nullptr) {
        return;
    }

    const SDL_FRect sdl_src{src.x, src.y, src.w, src.h};
    const SDL_FRect sdl_dst{dst.x, dst.y, dst.w, dst.h};
    const SDL_FRect* src_ptr = (src.w > 0.0F && src.h > 0.0F) ? &sdl_src : nullptr;

    SDL_FlipMode sdl_flip = SDL_FLIP_NONE;
    if (flip == FlipMode::Horizontal) {
        sdl_flip = SDL_FLIP_HORIZONTAL;
    } else if (flip == FlipMode::Vertical) {
        sdl_flip = SDL_FLIP_VERTICAL;
    }

    SDL_RenderTextureRotated(impl_->renderer, it->second.texture, src_ptr, &sdl_dst, 0.0, nullptr,
                             sdl_flip);
}

void Renderer::draw_rect_filled(const RectF& rect, Color color) {
    if (impl_ == nullptr || impl_->renderer == nullptr) {
        return;
    }

    SDL_SetRenderDrawBlendMode(impl_->renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(impl_->renderer, color.r, color.g, color.b, color.a);
    const SDL_FRect sdl_rect{rect.x, rect.y, rect.w, rect.h};
    SDL_RenderFillRect(impl_->renderer, &sdl_rect);
}

void Renderer::draw_rect_outline(const RectF& rect, Color color) {
    if (impl_ == nullptr || impl_->renderer == nullptr) {
        return;
    }

    SDL_SetRenderDrawBlendMode(impl_->renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(impl_->renderer, color.r, color.g, color.b, color.a);
    const SDL_FRect sdl_rect{rect.x, rect.y, rect.w, rect.h};
    SDL_RenderRect(impl_->renderer, &sdl_rect);
}

void Renderer::draw_point(Vec2 point, Color color) {
    if (impl_ == nullptr || impl_->renderer == nullptr) {
        return;
    }

    SDL_SetRenderDrawBlendMode(impl_->renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(impl_->renderer, color.r, color.g, color.b, color.a);
    SDL_RenderPoint(impl_->renderer, std::floor(point.x), std::floor(point.y));
}

void Renderer::draw_line(Vec2 a, Vec2 b, Color color) {
    if (impl_ == nullptr || impl_->renderer == nullptr) {
        return;
    }

    i32 x0 = static_cast<i32>(std::lround(a.x));
    i32 y0 = static_cast<i32>(std::lround(a.y));
    const i32 x1 = static_cast<i32>(std::lround(b.x));
    const i32 y1 = static_cast<i32>(std::lround(b.y));

    const i32 dx = std::abs(x1 - x0);
    const i32 sx = x0 < x1 ? 1 : -1;
    const i32 dy = -std::abs(y1 - y0);
    const i32 sy = y0 < y1 ? 1 : -1;
    i32 err = dx + dy;

    std::vector<SDL_FPoint> pts{};
    pts.reserve(static_cast<usize>(std::max(dx, -dy) + 1));

    constexpr i32 kMaxLinePixels = 4096;
    for (i32 i = 0; i < kMaxLinePixels; ++i) {
        pts.push_back(SDL_FPoint{static_cast<f32>(x0), static_cast<f32>(y0)});
        if (x0 == x1 && y0 == y1) {
            break;
        }
        const i32 e2 = err * 2;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }

    SDL_SetRenderDrawBlendMode(impl_->renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(impl_->renderer, color.r, color.g, color.b, color.a);
    SDL_RenderPoints(impl_->renderer, pts.data(), static_cast<int>(pts.size()));
}

void Renderer::draw_circle_outline(Vec2 center, i32 radius, Color color) {
    if (impl_ == nullptr || impl_->renderer == nullptr || radius < 0) {
        return;
    }

    const i32 cx = static_cast<i32>(std::lround(center.x));
    const i32 cy = static_cast<i32>(std::lround(center.y));

    if (radius == 0) {
        draw_point(Vec2{static_cast<f32>(cx), static_cast<f32>(cy)}, color);
        return;
    }

    std::vector<SDL_FPoint> pts{};
    pts.reserve(static_cast<usize>(radius * 8 + 8));

    i32 x = radius;
    i32 y = 0;
    i32 err = 1 - radius;
    while (x >= y) {
        const auto add = [&](i32 px, i32 py) {
            pts.push_back(SDL_FPoint{static_cast<f32>(px), static_cast<f32>(py)});
        };
        add(cx + x, cy + y);
        add(cx + y, cy + x);
        add(cx - y, cy + x);
        add(cx - x, cy + y);
        add(cx - x, cy - y);
        add(cx - y, cy - x);
        add(cx + y, cy - x);
        add(cx + x, cy - y);
        ++y;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            --x;
            err += 2 * (y - x + 1);
        }
    }

    SDL_SetRenderDrawBlendMode(impl_->renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(impl_->renderer, color.r, color.g, color.b, color.a);
    SDL_RenderPoints(impl_->renderer, pts.data(), static_cast<int>(pts.size()));
}

void Renderer::draw_circle_filled(Vec2 center, i32 radius, Color color) {
    if (impl_ == nullptr || impl_->renderer == nullptr || radius < 0) {
        return;
    }

    const i32 cx = static_cast<i32>(std::lround(center.x));
    const i32 cy = static_cast<i32>(std::lround(center.y));

    if (radius == 0) {
        draw_point(Vec2{static_cast<f32>(cx), static_cast<f32>(cy)}, color);
        return;
    }

    const i32 r2 = radius * radius;
    constexpr i32 kStackMaxRadius = 64;
    auto fill_spans = [&](SDL_FRect* out, i32& out_count) {
        out_count = 0;
        for (i32 dy = -radius; dy <= radius; ++dy) {
            const i32 rem = r2 - dy * dy;
            if (rem < 0) {
                continue;
            }
            const i32 dx = static_cast<i32>(std::sqrt(static_cast<double>(rem)));
            out[out_count++] = SDL_FRect{
                static_cast<f32>(cx - dx),
                static_cast<f32>(cy + dy),
                static_cast<f32>(dx * 2 + 1),
                1.0F,
            };
        }
    };

    SDL_SetRenderDrawBlendMode(impl_->renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(impl_->renderer, color.r, color.g, color.b, color.a);
    if (radius <= kStackMaxRadius) {
        std::array<SDL_FRect, static_cast<usize>(kStackMaxRadius * 2 + 1)> stack_spans{};
        i32 span_count = 0;
        fill_spans(stack_spans.data(), span_count);
        if (span_count > 0) {
            SDL_RenderFillRects(impl_->renderer, stack_spans.data(), span_count);
        }
    } else {
        std::vector<SDL_FRect> heap_spans(static_cast<usize>(radius * 2 + 1));
        i32 span_count = 0;
        fill_spans(heap_spans.data(), span_count);
        if (span_count > 0) {
            SDL_RenderFillRects(impl_->renderer, heap_spans.data(), span_count);
        }
    }
}

void Renderer::draw_dithered_triangle(Vec2 p0, Vec2 p1, Vec2 p2, Color color, u8 dither_step) {
    if (impl_ == nullptr || impl_->renderer == nullptr) {
        return;
    }

    const f32 out_w = output_size().x;
    const f32 out_h = output_size().y;
    if (out_w <= 0.0F || out_h <= 0.0F) {
        return;
    }

    const f32 area = (p1.x - p0.x) * (p2.y - p0.y) - (p1.y - p0.y) * (p2.x - p0.x);
    if (std::abs(area) < 0.5F) {
        return;
    }

    const i32 min_x = std::max(0, static_cast<i32>(std::floor(std::min({p0.x, p1.x, p2.x}))));
    const i32 max_x = std::min(static_cast<i32>(out_w) - 1,
                               static_cast<i32>(std::ceil(std::max({p0.x, p1.x, p2.x}))));
    const i32 min_y = std::max(0, static_cast<i32>(std::floor(std::min({p0.y, p1.y, p2.y}))));
    const i32 max_y = std::min(static_cast<i32>(out_h) - 1,
                               static_cast<i32>(std::ceil(std::max({p0.y, p1.y, p2.y}))));
    if (min_x > max_x || min_y > max_y) {
        return;
    }

    const u8 step = dither_step == 0U ? 1U : dither_step;

    // Normalize winding so edge checks are >= 0 inside.
    const Vec2 a = p0;
    const Vec2 b = area > 0.0F ? p1 : p2;
    const Vec2 c = area > 0.0F ? p2 : p1;

    std::vector<SDL_FPoint> pts{};
    const i32 bw = max_x - min_x + 1;
    const i32 bh = max_y - min_y + 1;
    pts.reserve(static_cast<usize>((bw * bh) / static_cast<i32>(step) + 1));

    for (i32 py = min_y; py <= max_y; ++py) {
        const f32 fy = static_cast<f32>(py) + 0.5F;
        for (i32 px = min_x; px <= max_x; ++px) {
            if (step == 2U) {
                if (((px + py) & 1) != 0) {
                    continue;
                }
            } else if (step > 1U) {
                if (((px + py) % static_cast<i32>(step)) != 0) {
                    continue;
                }
            }

            const f32 fx = static_cast<f32>(px) + 0.5F;
            const f32 e0 = (b.x - a.x) * (fy - a.y) - (b.y - a.y) * (fx - a.x);
            const f32 e1 = (c.x - b.x) * (fy - b.y) - (c.y - b.y) * (fx - b.x);
            const f32 e2 = (a.x - c.x) * (fy - c.y) - (a.y - c.y) * (fx - c.x);
            if (e0 >= 0.0F && e1 >= 0.0F && e2 >= 0.0F) {
                pts.push_back(SDL_FPoint{static_cast<f32>(px), static_cast<f32>(py)});
            }
        }
    }

    if (pts.empty()) {
        return;
    }

    SDL_SetRenderDrawBlendMode(impl_->renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(impl_->renderer, color.r, color.g, color.b, color.a);
    SDL_RenderPoints(impl_->renderer, pts.data(), static_cast<int>(pts.size()));
}

}  // namespace wope
