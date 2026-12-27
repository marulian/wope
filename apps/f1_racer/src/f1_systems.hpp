#pragma once

#include <entt/entity/entity.hpp>

#include "f1_components.hpp"
#include "f1_tracks.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/system.hpp"
#include "wope/platform/input_frame.hpp"

namespace wope {
class EventBus;
class Input;
class Renderer;
}  // namespace wope

namespace f1_racer {

[[nodiscard]] wope::PlayerInputFrame encode_f1_input(const CarInputComponent& input) noexcept;
[[nodiscard]] CarInputComponent decode_f1_input(const wope::PlayerInputFrame& frame) noexcept;
[[nodiscard]] wope::PlayerInputFrame sample_local_f1_input(const wope::Input& input) noexcept;

void sort_race_standings(entt::registry& registry, RaceStateComponent& race_state);
void log_final_leaderboard(const entt::registry& registry, const RaceStateComponent& race_state,
                           const TrackData& track);
void finish_remaining_ai_racers(entt::registry& registry, const TrackData& track,
                                wope::EventBus& events, wope::u32 max_steps = 3600U);

class PlayerInputSystem final : public wope::ecs::ISystem {
public:
    explicit PlayerInputSystem(const wope::Input& input);

    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const wope::Input& input_;
};

class AIRacerSystem final : public wope::ecs::ISystem {
public:
    explicit AIRacerSystem(const TrackData* track);

    void set_track(const TrackData* track) noexcept { track_ = track; }
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const TrackData* track_{nullptr};
};

class CarPhysicsSystem final : public wope::ecs::ISystem {
public:
    CarPhysicsSystem(const TrackData* track, wope::EventBus& events);

    void set_track(const TrackData* track) noexcept { track_ = track; }
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const TrackData* track_{nullptr};
    wope::EventBus& events_;
};

class RaceTimingSystem final : public wope::ecs::ISystem {
public:
    RaceTimingSystem(const TrackData* track, wope::EventBus& events, entt::entity state_entity);

    void set_track(const TrackData* track) noexcept { track_ = track; }
    void set_state_entity(entt::entity state_entity) noexcept { state_entity_ = state_entity; }
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    const TrackData* track_{nullptr};
    wope::EventBus& events_;
    entt::entity state_entity_{entt::null};
};

class CarVisualSyncSystem final : public wope::ecs::ISystem {
public:
    CarVisualSyncSystem(entt::entity state_entity, entt::entity camera_entity);

    void set_track(const TrackData* track) noexcept { track_ = track; }
    void reset_transient() noexcept {
        wheel_phase_.fill(0.0F);
        last_skid_valid_.fill(false);
    }
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    entt::entity state_entity_{entt::null};
    entt::entity camera_entity_{entt::null};
    const TrackData* track_{nullptr};
    std::array<wope::f32, kCarCount> wheel_phase_{};
    std::array<wope::Vec2, kCarCount> last_skid_pos_{};
    std::array<bool, kCarCount> last_skid_valid_{};
    wope::DeterministicRng visual_rng_{0x51A2C50F1ULL};
};

class TrackOverlayRenderSystem final : public wope::ecs::ISystem {
public:
    TrackOverlayRenderSystem(wope::Renderer& renderer, wope::Vec2 viewport_size,
                             const TrackData* track, entt::entity state_entity);

    void set_track(const TrackData* track) noexcept { track_ = track; }
    void set_cloud_shadow_texture(wope::TextureHandle tex) noexcept { cloud_shadow_tex_ = tex; }
    void render_ground(entt::registry& registry, const wope::components::WorldCanvasFrame& frame);
    void render_underpass_fx(entt::registry& registry,
                             const wope::components::WorldCanvasFrame& frame);
    void render_overpass_deck(entt::registry& registry,
                              const wope::components::WorldCanvasFrame& frame);
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    void draw_destructibles_for_layer(const RaceStateComponent& state,
                                      const wope::components::WorldCanvasFrame& frame,
                                      wope::u8 target_layer);
    void draw_car_explosions_for_layer(entt::registry& registry,
                                       const wope::components::WorldCanvasFrame& frame,
                                       wope::u8 target_layer);

    wope::Renderer& renderer_;
    wope::Vec2 viewport_size_{320.0F, 220.0F};
    const TrackData* track_{nullptr};
    entt::entity state_entity_{entt::null};
    wope::TextureHandle cloud_shadow_tex_{};
};

}  // namespace f1_racer
