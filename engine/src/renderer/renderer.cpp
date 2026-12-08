#include "wope/renderer/renderer.hpp"

#include <SDL3/SDL.h>

#include <unordered_map>

#include "wope/core/log.hpp"
#include "wope/platform/window.hpp"

namespace wope {

struct Renderer::Impl {
    SDL_Renderer* renderer{nullptr};
    std::unordered_map<u32, SDL_Texture*> textures{};
    u32 next_texture_id{1};
};

Renderer::Renderer(RendererConfig config)
    : impl_(std::make_unique<Impl>()), config_(config) {}

Renderer::~Renderer() {
    shutdown();
}

bool Renderer::initialize(Window& window) {
    if (impl_ == nullptr) {
        impl_ = std::make_unique<Impl>();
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

    if (config_.vsync) {
        if (!SDL_SetRenderVSync(impl_->renderer, 1)) {
            Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
        }
    }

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

    for (auto& [id, texture] : impl_->textures) {
        if (texture != nullptr) {
            SDL_DestroyTexture(texture);
        }
    }
    impl_->textures.clear();

    if (impl_->renderer != nullptr) {
        SDL_DestroyRenderer(impl_->renderer);
        impl_->renderer = nullptr;
    }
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
    impl_->textures.emplace(id, texture);
    return TextureHandle{id};
}

TextureHandle Renderer::create_render_target(u32 width, u32 height, ScaleMode scale_mode) {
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
    if (!SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE)) {
        Log::write(LogLevel::Warn, "Renderer", SDL_GetError());
    }

    const u32 id = impl_->next_texture_id++;
    impl_->textures.emplace(id, texture);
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
    if (it != impl_->textures.end() && it->second != nullptr) {
        if (!SDL_SetRenderTarget(impl_->renderer, it->second)) {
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
        if (it->second != nullptr) {
            SDL_DestroyTexture(it->second);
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
    if (it == impl_->textures.end() || it->second == nullptr) {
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

    SDL_RenderTextureRotated(impl_->renderer, it->second, src_ptr, &sdl_dst, 0.0, nullptr,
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

}  // namespace wope
