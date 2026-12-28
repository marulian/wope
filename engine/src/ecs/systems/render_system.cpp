#include "wope/ecs/systems/render_system.hpp"

#include <algorithm>
#include <cmath>
#include <entt/entity/registry.hpp>
#include <vector>

#include "wope/core/time.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/sprite.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/renderer/renderer.hpp"

namespace wope::systems {

namespace {

struct SpriteDrawItem {
    i32 sort_layer{0};
    f32 sort_y{0.0F};
    TextureHandle texture{};
    RectF src{};
    RectF dst{};
    FlipMode flip{FlipMode::None};
};

}  // namespace

RenderSystem::RenderSystem(Renderer& renderer, Vec2 viewport_size, f32 pixels_per_unit)
    : renderer_(renderer),
      viewport_size_(viewport_size),
      pixels_per_unit_(pixels_per_unit > 0.0F ? pixels_per_unit : 1.0F) {}

void RenderSystem::set_overlay_after_layer(i32 max_background_layer,
                                           LayerOverlayCallback callback) {
    overlays_.clear();
    add_overlay_after_layer(max_background_layer, std::move(callback));
}

void RenderSystem::add_overlay_after_layer(i32 max_background_layer,
                                           LayerOverlayCallback callback) {
    if (!callback) {
        return;
    }
    overlays_.push_back(LayerOverlayEntry{
        .max_background_layer = max_background_layer,
        .callback = std::move(callback),
    });
    std::stable_sort(overlays_.begin(), overlays_.end(),
                     [](const LayerOverlayEntry& a, const LayerOverlayEntry& b) {
                         return a.max_background_layer < b.max_background_layer;
                     });
}

void RenderSystem::clear_overlays() noexcept {
    overlays_.clear();
}

void RenderSystem::update(entt::registry& registry, [[maybe_unused]] f32 dt) {
    const TimeStep* ts = registry.ctx().find<TimeStep>();
    const f32 interp_alpha = (ts != nullptr && std::isfinite(ts->interpolation_alpha))
                                 ? std::clamp(ts->interpolation_alpha, 0.0F, 1.0F)
                                 : 1.0F;
    const auto cam = components::resolve_primary_camera(registry, interp_alpha);
    const f32 ppu = pixels_per_unit_;
    const auto frame = components::compute_world_canvas_frame(cam.position * ppu,
                                                              viewport_size_ * ppu, cam.zoom);

    const f32 visible_left = frame.world_origin.x;
    const f32 visible_top = frame.world_origin.y;
    const f32 visible_right =
        frame.world_origin.x + std::ceil(frame.canvas_src.x + frame.visible_size.x) + 1.0F;
    const f32 visible_bottom =
        frame.world_origin.y + std::ceil(frame.canvas_src.y + frame.visible_size.y) + 1.0F;

    struct TilemapDrawItem {
        i32 sort_layer{0};
        entt::entity entity{entt::null};
    };

    auto draw_tilemap = [&](entt::entity entity) {
        const auto& map = registry.get<components::TilemapComponent>(entity);
        const auto& tf = registry.get<components::TransformComponent>(entity);
        if (!map.tileset.valid() || map.width == 0U || map.height == 0U || map.tile_size == 0U ||
            map.tileset_columns == 0U) {
            return;
        }

        const f32 tile_sz = static_cast<f32>(map.tile_size);
        const f32 origin_x = tf.position.x * ppu;
        const f32 origin_y = tf.position.y * ppu;
        const i32 min_tx = std::max(
            0, static_cast<i32>(std::floor((visible_left - origin_x) / tile_sz)));
        const i32 min_ty = std::max(
            0, static_cast<i32>(std::floor((visible_top - origin_y) / tile_sz)));
        const i32 max_tx = std::min(
            static_cast<i32>(map.width) - 1,
            static_cast<i32>(std::floor((visible_right - origin_x) / tile_sz)));
        const i32 max_ty = std::min(
            static_cast<i32>(map.height) - 1,
            static_cast<i32>(std::floor((visible_bottom - origin_y) / tile_sz)));

        for (i32 ty = min_ty; ty <= max_ty; ++ty) {
            for (i32 tx = min_tx; tx <= max_tx; ++tx) {
                const u16 tile_id = map.tile_at(tx, ty);
                if (map.transparent_zero && tile_id == 0U) {
                    continue;
                }
                const u32 col = static_cast<u32>(tile_id) % map.tileset_columns;
                const u32 row = static_cast<u32>(tile_id) / map.tileset_columns;

                const RectF src{
                    static_cast<f32>(col * map.tile_size),
                    static_cast<f32>(row * map.tile_size),
                    tile_sz,
                    tile_sz,
                };
                const Vec2 canvas_pos = components::snap_to_canvas_grid(
                    Vec2{
                        origin_x + static_cast<f32>(tx) * tile_sz,
                        origin_y + static_cast<f32>(ty) * tile_sz,
                    },
                    frame.world_origin);
                const RectF dst{canvas_pos.x, canvas_pos.y, tile_sz, tile_sz};
                renderer_.draw_texture(map.tileset, src, dst);
            }
        }
    };

    // Collect tilemaps sorted by sort_layer so foreground overhang layers render above sprites.
    std::vector<TilemapDrawItem> tilemaps{};
    auto map_view = registry.view<components::TilemapComponent, components::TransformComponent>();
    tilemaps.reserve(map_view.size_hint());
    for (auto entity : map_view) {
        const auto& map = map_view.get<components::TilemapComponent>(entity);
        if (!map.tileset.valid() || map.width == 0U || map.height == 0U || map.tile_size == 0U ||
            map.tileset_columns == 0U) {
            continue;
        }
        tilemaps.push_back(TilemapDrawItem{
            .sort_layer = map.sort_layer,
            .entity = entity,
        });
    }
    std::sort(tilemaps.begin(), tilemaps.end(),
              [](const TilemapDrawItem& a, const TilemapDrawItem& b) {
                  return a.sort_layer < b.sort_layer;
              });

    // Collect and Y-sort sprites on the exact same 1:1 integer pixel grid.
    std::vector<SpriteDrawItem> items{};
    auto sprite_view = registry.view<components::SpriteComponent, components::TransformComponent>();
    items.reserve(sprite_view.size_hint());

    for (auto entity : sprite_view) {
        const auto& sprite = sprite_view.get<components::SpriteComponent>(entity);
        if (!sprite.visible || !sprite.texture.valid()) {
            continue;
        }
        if (const auto* zoom_vis = registry.try_get<components::ZoomVisibilityComponent>(entity);
            zoom_vis != nullptr && !zoom_vis->is_visible_at(cam.zoom)) {
            continue;
        }
        const auto& tf = sprite_view.get<components::TransformComponent>(entity);
        Vec3 render_pos = tf.position;
        Vec3 render_scale = tf.scale;
        if (const auto* prev = registry.try_get<components::PreviousTransformComponent>(entity);
            prev != nullptr) {
            render_pos = components::interpolate_position(*prev, tf, interp_alpha);
            render_scale = components::interpolate_scale(*prev, tf, interp_alpha);
        }
        const Vec2 canvas_pos = components::snap_to_canvas_grid(
            Vec2{render_pos.x * ppu - sprite.origin.x, render_pos.y * ppu - sprite.origin.y},
            frame.world_origin);
        const RectF dst{
            canvas_pos.x,
            canvas_pos.y,
            std::round(sprite.size.x * render_scale.x),
            std::round(sprite.size.y * render_scale.y),
        };

        items.push_back(SpriteDrawItem{
            .sort_layer = sprite.sort_layer,
            .sort_y = render_pos.y,
            .texture = sprite.texture,
            .src = sprite.source_rect,
            .dst = dst,
            .flip = sprite.flip,
        });
    }

    std::sort(items.begin(), items.end(), [](const SpriteDrawItem& a, const SpriteDrawItem& b) {
        if (a.sort_layer != b.sort_layer) {
            return a.sort_layer < b.sort_layer;
        }
        return a.sort_y < b.sort_y;
    });

    usize overlay_idx = 0U;
    auto maybe_flush_overlays = [&](i32 next_layer) {
        while (overlay_idx < overlays_.size() &&
               next_layer > overlays_[overlay_idx].max_background_layer) {
            overlays_[overlay_idx].callback(registry, frame);
            ++overlay_idx;
        }
    };

    usize map_idx = 0U;
    for (const auto& item : items) {
        while (map_idx < tilemaps.size() && tilemaps[map_idx].sort_layer <= item.sort_layer) {
            maybe_flush_overlays(tilemaps[map_idx].sort_layer);
            draw_tilemap(tilemaps[map_idx].entity);
            ++map_idx;
        }
        maybe_flush_overlays(item.sort_layer);
        renderer_.draw_texture(item.texture, item.src, item.dst, item.flip);
    }
    while (map_idx < tilemaps.size()) {
        maybe_flush_overlays(tilemaps[map_idx].sort_layer);
        draw_tilemap(tilemaps[map_idx].entity);
        ++map_idx;
    }
    while (overlay_idx < overlays_.size()) {
        overlays_[overlay_idx].callback(registry, frame);
        ++overlay_idx;
    }
}

}  // namespace wope::systems
