#include "wope/ecs/systems/sprite_animation_system.hpp"

#include <entt/entity/registry.hpp>

#include "wope/ecs/components/sprite.hpp"

namespace wope::systems {

void SpriteAnimationSystem::update(entt::registry& registry, f32 dt) {
    auto view = registry.view<components::SpriteComponent, components::SpriteAnimationComponent>();
    for (auto entity : view) {
        auto& sprite = view.get<components::SpriteComponent>(entity);
        auto& anim = view.get<components::SpriteAnimationComponent>(entity);

        if (anim.playing && anim.frame_count > 1U && anim.frame_duration > 0.0F) {
            anim.timer += dt;
            while (anim.timer >= anim.frame_duration) {
                anim.timer -= anim.frame_duration;
                if (anim.current_frame + 1U < anim.frame_count) {
                    ++anim.current_frame;
                } else if (anim.loop) {
                    anim.current_frame = 0U;
                } else {
                    anim.playing = false;
                    break;
                }
            }
        }

        sprite.source_rect = RectF{
            static_cast<f32>(static_cast<i32>(anim.current_frame) * anim.frame_width),
            static_cast<f32>(anim.row * anim.frame_height),
            static_cast<f32>(anim.frame_width),
            static_cast<f32>(anim.frame_height),
        };
    }
}

}  // namespace wope::systems
