#include "wope/ecs/systems/render_system.hpp"

#include <algorithm>
#include <cmath>
#include <entt/entity/registry.hpp>
#include <vector>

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

RenderSystem::RenderSystem(Renderer& renderer, Vec2 viewport_size)
    : renderer_(renderer), viewport_size_(viewport_size) {}

void RenderSystem::update(entt::registry& registry, [[maybe_unused]] f32 dt) {
    Vec2 camera_pos{0.0F, 0.0F};
    f32 camera_zoom = 1.0F;
    auto cam_view = registry.view<components::CameraComponent, components::TransformComponent>();
    for (auto entity : cam_view) {
        const auto& cam = cam_view.get<components::CameraComponent>(entity);
        if (cam.is_primary) {
            const auto& tf = cam_view.get<components::TransformComponent>(entity);
            camera_pos.x = tf.position.x;
            camera_pos.y = tf.position.y;
            camera_zoom = std::max(0.05F, cam.zoom);
            break;
        }
    }

    const f32 view_cx = camera_pos.x + viewport_size_.x * 0.5F;
    const f32 view_cy = camera_pos.y + viewport_size_.y * 0.5F;
    const f32 visible_half_w = (viewport_size_.x * 0.5F) / camera_zoom;
    const f32 visible_half_h = (viewport_size_.y * 0.5F) / camera_zoom;
    const f32 visible_left = view_cx - visible_half_w;
    const f32 visible_top = view_cy - visible_half_h;
    const f32 visible_right = view_cx + visible_half_w;
    const f32 visible_bottom = view_cy + visible_half_h;

    // Draw visible tiles from tilemaps, culled to the zoomed playfield viewport.
    auto map_view = registry.view<components::TilemapComponent, components::TransformComponent>();
    for (auto entity : map_view) {
        const auto& map = map_view.get<components::TilemapComponent>(entity);
        const auto& tf = map_view.get<components::TransformComponent>(entity);
        if (!map.tileset.valid() || map.width == 0U || map.height == 0U || map.tile_size == 0U ||
            map.tileset_columns == 0U) {
            continue;
        }

        const f32 tile_sz = static_cast<f32>(map.tile_size);
        const i32 min_tx = std::max(
            0, static_cast<i32>(std::floor((visible_left - tf.position.x) / tile_sz)));
        const i32 min_ty = std::max(
            0, static_cast<i32>(std::floor((visible_top - tf.position.y) / tile_sz)));
        const i32 max_tx = std::min(
            static_cast<i32>(map.width) - 1,
            static_cast<i32>(std::floor((visible_right - tf.position.x) / tile_sz)));
        const i32 max_ty = std::min(
            static_cast<i32>(map.height) - 1,
            static_cast<i32>(std::floor((visible_bottom - tf.position.y) / tile_sz)));

        for (i32 ty = min_ty; ty <= max_ty; ++ty) {
            for (i32 tx = min_tx; tx <= max_tx; ++tx) {
                const u16 tile_id = map.tile_at(tx, ty);
                const u32 col = static_cast<u32>(tile_id) % map.tileset_columns;
                const u32 row = static_cast<u32>(tile_id) / map.tileset_columns;

                const RectF src{
                    static_cast<f32>(col * map.tile_size),
                    static_cast<f32>(row * map.tile_size),
                    tile_sz,
                    tile_sz,
                };
                const RectF world_tile{
                    tf.position.x + static_cast<f32>(tx) * tile_sz,
                    tf.position.y + static_cast<f32>(ty) * tile_sz,
                    tile_sz,
                    tile_sz,
                };
                const RectF dst = components::project_world_to_screen(
                    world_tile, camera_pos, viewport_size_, camera_zoom);
                renderer_.draw_texture(map.tileset, src, dst);
            }
        }
    }

    // Collect and Y-sort visible sprites.
    std::vector<SpriteDrawItem> items{};
    auto sprite_view = registry.view<components::SpriteComponent, components::TransformComponent>();
    items.reserve(sprite_view.size_hint());

    for (auto entity : sprite_view) {
        const auto& sprite = sprite_view.get<components::SpriteComponent>(entity);
        if (!sprite.visible || !sprite.texture.valid()) {
            continue;
        }
        const auto& tf = sprite_view.get<components::TransformComponent>(entity);
        const RectF world_sprite{
            tf.position.x - sprite.origin.x,
            tf.position.y - sprite.origin.y,
            sprite.size.x * tf.scale.x,
            sprite.size.y * tf.scale.y,
        };
        const RectF dst = components::project_world_to_screen(
            world_sprite, camera_pos, viewport_size_, camera_zoom);

        items.push_back(SpriteDrawItem{
            .sort_layer = sprite.sort_layer,
            .sort_y = tf.position.y,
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

    for (const auto& item : items) {
        renderer_.draw_texture(item.texture, item.src, item.dst, item.flip);
    }
}

}  // namespace wope::systems
