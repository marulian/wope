#pragma once

#include <span>
#include <vector>

#include <entt/entity/entity.hpp>
#include <entt/fwd.hpp>

#include "tu3d_components.hpp"
#include "tu3d_systems.hpp"
#include "tu3d_types.hpp"
#include "wope/core/events.hpp"
#include "wope/core/types.hpp"
#include "wope/ecs/registry_utils.hpp"
#include "wope/ecs/systems/collision_system.hpp"
#include "wope/net/simulation.hpp"

namespace tank_u_3d {

struct TankU3DSimConfig {
    wope::u32 stage_index{0U};
    wope::u64 match_seed{0ULL};
    bool is_multiplayer{false};
    wope::u32 human_count{1U};
    wope::u32 local_player_slot{0U};
    GamePhase start_phase{GamePhase::StageIntro};
};

/// Deterministic fixed-tick (60 Hz) Tank U 3D simulation driving SP/local co-op and GGPO rollback MP.
class TankU3DSimulation final : public wope::net::ISimulation {
public:
    static constexpr wope::f32 kFixedDt = 1.0F / 60.0F;
    static constexpr wope::u8 kSnapshotVersion = 2U;

    explicit TankU3DSimulation(entt::registry& registry);

    void reset_match(const TankU3DSimConfig& cfg, entt::entity state_entity);
    void advance_to_stage(wope::u32 next_stage_index, bool reset_score_and_lives);
    void drop_in_local_player(wope::u32 player_index);

    void advance_tick(wope::u32 tick, std::span<const wope::PlayerInputFrame> inputs) override;
    void advance_tick_with_context(const wope::net::TickContext& ctx,
                                   std::span<const wope::PlayerInputFrame> inputs) override;
    void save_state(wope::net::ByteWriter& writer) const override;
    [[nodiscard]] bool load_state(wope::net::ByteReader& reader) override;

    [[nodiscard]] const char* stage_name() const noexcept { return stage_name_; }
    [[nodiscard]] std::vector<SimEvent> drain_sim_events();

private:
    void destroy_stage_and_dynamic_entities();
    void destroy_dynamic_entities();
    void destroy_forest_entities();
    void spawn_forest_entities(const std::vector<wope::Vec2>& positions);
    void build_stage_entities(TankU3DStateComponent& state, wope::u32 stage_index);
    void spawn_initial_player_spawns(TankU3DStateComponent& state);

    entt::registry& registry_;
    // Declared before systems that hold references to these members.
    wope::EventBus sim_events_bus_{};
    std::vector<SimEvent> presentation_events_{};
    std::vector<TankKind> wave_queue_{};
    const char* stage_name_{"CLASSIC ARENA"};
    entt::entity state_entity_{entt::null};

    SpawnAndEffectsSystem spawn_sys_;
    PlayerTankSystem player_sys_;
    EnemyTankAISystem enemy_ai_sys_;
    TankBlockingSystem blocking_sys_{};
    wope::systems::CollisionSystem collision_sys_;
    GiantEnemySystem giant_sys_;
    BulletSystem bullet_sys_;
    PowerUpSystem powerup_sys_;

    wope::net::ResimTracker resim_tracker_{};
    std::vector<entt::entity> destroy_scratch_{};
    mutable std::vector<wope::ecs::SortedEntity<wope::u32>> snap_scratch_{};
};

}  // namespace tank_u_3d
