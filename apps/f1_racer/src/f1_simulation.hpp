#pragma once

#include <array>
#include <span>

#include <entt/entity/entity.hpp>
#include <entt/fwd.hpp>

#include "f1_components.hpp"
#include "f1_systems.hpp"
#include "f1_tracks.hpp"
#include "f1_types.hpp"
#include "wope/core/types.hpp"
#include "wope/net/simulation.hpp"

namespace wope {
class EventBus;
}  // namespace wope

namespace f1_racer {

struct F1SimConfig {
    CircuitId circuit_id{CircuitId::Monza};
    wope::u64 match_seed{0ULL};
    bool is_multiplayer{false};
    wope::u32 human_count{1U};
    wope::u32 local_player_slot{kPlayerStartSlot};
    wope::u32 total_laps{kTotalLaps};
};

/// Deterministic fixed-tick (60 Hz) simulation wrapper driving both SP and GGPO rollback MP.
class F1Simulation final : public wope::net::ISimulation {
public:
    static constexpr wope::f32 kFixedDt = 1.0F / 60.0F;
    static constexpr wope::u32 kCountdownTicks = 192U;  // 3.20s at 60 Hz.
    static constexpr wope::u32 kSpCheckeredTicks = 75U;  // 1.25s coast.
    static constexpr wope::f32 kMpFinishTimeoutSec = 15.0F;

    F1Simulation(entt::registry& registry, wope::EventBus& events);

    void reset(const F1SimConfig& cfg, const TrackData* track, entt::entity state_entity,
               const std::array<entt::entity, kCarCount>& car_entities);

    void set_track(const TrackData* track) noexcept;

    void advance_tick(wope::u32 tick, std::span<const wope::PlayerInputFrame> inputs) override;
    void advance_tick_with_context(const wope::net::TickContext& ctx,
                                   std::span<const wope::PlayerInputFrame> inputs) override;
    void save_state(wope::net::ByteWriter& writer) const override;
    [[nodiscard]] bool load_state(wope::net::ByteReader& reader) override;

    [[nodiscard]] wope::f32 go_flash_remaining() const noexcept { return go_flash_timer_; }
    void decay_visual_timers(wope::f32 dt) noexcept;

private:
    void flush_pending_logs(const RaceStateComponent& state);

    entt::registry& registry_;
    wope::EventBus& events_;
    const TrackData* track_{nullptr};
    entt::entity state_entity_{entt::null};
    std::array<entt::entity, kCarCount> car_entities_{
        entt::null, entt::null, entt::null, entt::null, entt::null, entt::null};
    AIRacerSystem ai_sys_{nullptr};
    CarPhysicsSystem phys_sys_;
    RaceTimingSystem timing_sys_;
    F1SimConfig config_{};
    wope::net::ResimTracker resim_tracker_{};
    std::array<wope::u32, kCarCount> logged_laps_{};
    bool logged_final_{false};
    bool wreck_banner_shown_{false};
    wope::f32 go_flash_timer_{0.0F};
};

}  // namespace f1_racer
