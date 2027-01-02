#pragma once

/**
 * @file fpc_simulation.hpp
 * @brief Headless-testable deterministic ECS simulation and ISystem implementations for
 *        Florida Phone Call. Decoupled from SDL3, windowing, and rendering.
 */

#include <entt/entity/registry.hpp>
#include <memory>
#include <string_view>
#include <vector>

#include "fpc_components.hpp"
#include "fpc_levels.hpp"
#include "fpc_types.hpp"
#include "wope/core/events.hpp"
#include "wope/core/rng.hpp"
#include "wope/core/types.hpp"
#include "wope/ecs/system.hpp"
#include "wope/renderer/effects.hpp"
#include "wope/renderer/ui.hpp"

namespace florida_phone_call {

class FpcSimulation;

// --- Modular ECS Systems (behavior strictly separated from pure-data components) ---

class MovementCollisionSystem final : public wope::ecs::ISystem {
public:
    explicit MovementCollisionSystem(FpcSimulation& sim) noexcept : sim_(sim) {}
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    FpcSimulation& sim_;
};

class WeaponCombatSystem final : public wope::ecs::ISystem {
public:
    explicit WeaponCombatSystem(FpcSimulation& sim) noexcept : sim_(sim) {}
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    FpcSimulation& sim_;
};

class ExplosiveSystem final : public wope::ecs::ISystem {
public:
    explicit ExplosiveSystem(FpcSimulation& sim) noexcept : sim_(sim) {}
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    FpcSimulation& sim_;
};

class EnemyAISystem final : public wope::ecs::ISystem {
public:
    explicit EnemyAISystem(FpcSimulation& sim) noexcept : sim_(sim) {}
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    FpcSimulation& sim_;
};

class BossAISystem final : public wope::ecs::ISystem {
public:
    explicit BossAISystem(FpcSimulation& sim) noexcept : sim_(sim) {}
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    FpcSimulation& sim_;
};

class ProgressionScoreSystem final : public wope::ecs::ISystem {
public:
    explicit ProgressionScoreSystem(FpcSimulation& sim) noexcept : sim_(sim) {}
    void update(entt::registry& registry, wope::f32 dt) override;

private:
    FpcSimulation& sim_;
};

/// Owns the EnTT registry, EventBus, active LevelGrid, and ordered ECS systems.
/// Runs identically inside the live app and inside headless CTest simulation suites.
class FpcSimulation : public wope::NonCopyable {
public:
    explicit FpcSimulation(wope::u64 rng_seed = 0xF1081DA1987ULL);
    ~FpcSimulation() = default;

    // --- Game Flow & Lifecycle ---
    void start_new_game(wope::u64 rng_seed = 0xF1081DA1987ULL);
    void load_level(wope::u32 level_index, bool show_briefing = true);
    void restart_current_level(bool show_briefing = false);
    void begin_playing_from_briefing();
    void advance_to_next_level();
    void toggle_pause();
    void return_to_title();

    /// Advances one fixed simulation tick (typically 1/60s), flushing EventBus after systems run.
    void step(const FpcInputState& input, wope::f32 dt);

    // --- Read-Only State & Snapshot Inspection ---
    [[nodiscard]] GameState game_state() const noexcept { return game_state_; }
    [[nodiscard]] wope::u32 current_level_index() const noexcept { return level_index_; }
    [[nodiscard]] const LevelGrid& level() const noexcept { return level_; }
    [[nodiscard]] LevelGrid& level_mut() noexcept { return level_; }
    [[nodiscard]] const entt::registry& registry() const noexcept { return registry_; }
    [[nodiscard]] entt::registry& registry() noexcept { return registry_; }
    [[nodiscard]] const wope::EventBus& events() const noexcept { return events_; }
    [[nodiscard]] wope::EventBus& events() noexcept { return events_; }
    [[nodiscard]] entt::entity player_entity() const noexcept { return player_entity_; }
    [[nodiscard]] entt::entity boss_entity() const noexcept { return boss_entity_; }

    [[nodiscard]] HudSnapshot hud_snapshot() const noexcept;
    [[nodiscard]] const ComboScoreState& score_state() const noexcept { return score_; }
    [[nodiscard]] ComboScoreState& score_state_mut() noexcept { return score_; }
    [[nodiscard]] wope::Vec2 camera_position() const noexcept { return camera_top_left_; }
    [[nodiscard]] wope::Vec2 camera_shake_offset() const noexcept { return camera_shake_offset_; }
    [[nodiscard]] wope::f32 hitstop_timer() const noexcept { return hitstop_timer_; }
    [[nodiscard]] wope::f32 damage_flash_timer() const noexcept { return damage_flash_timer_; }
    [[nodiscard]] wope::f32 stage_clear_pulse() const noexcept { return stage_clear_pulse_; }
    [[nodiscard]] bool stage_enemies_cleared() const noexcept { return stage_enemies_cleared_; }
    [[nodiscard]] wope::u32 alive_enemy_count() const noexcept;
    [[nodiscard]] wope::u32 tick_count() const noexcept { return tick_count_; }
    [[nodiscard]] const FpcInputState& current_input() const noexcept { return current_input_; }
    [[nodiscard]] wope::DeterministicRng& rng() noexcept { return rng_; }
    [[nodiscard]] const wope::ui::BannerState& banner() const noexcept { return banner_; }

    // --- Ephemeral Timed VFX Buffers (read by FpcRenderer) ---
    [[nodiscard]] const wope::fx::TimedFxBuffer<BulletTracerFx>& tracers() const noexcept {
        return tracers_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<MeleeArcFx>& melee_arcs() const noexcept {
        return melee_arcs_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<RocketTelegraphFx>& rocket_telegraphs()
        const noexcept {
        return rocket_telegraphs_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<MuzzleFlashFx>& muzzle_flashes() const noexcept {
        return muzzle_flashes_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<wope::fx::PulseRing2D>& pulse_rings()
        const noexcept {
        return pulse_rings_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<wope::fx::Fireball2D>& explosions()
        const noexcept {
        return explosions_;
    }
    [[nodiscard]] const wope::fx::SmokePuffBuffer2D& smoke_puffs() const noexcept {
        return smoke_puffs_;
    }

    // --- Gameplay Actions & Test/System Hooks ---
    void set_game_state(GameState next_state) noexcept { game_state_ = next_state; }
    void mark_stage_enemies_cleared(bool cleared) noexcept { stage_enemies_cleared_ = cleared; }
    void show_banner(std::string_view text, wope::f32 duration, wope::Color color);

    void alert_enemies_in_radius(wope::Vec2 origin, wope::f32 radius);
    void trigger_explosion(wope::Vec2 origin, wope::f32 radius, wope::f32 damage, bool from_boss,
                           entt::entity source);
    void damage_actor(entt::entity target, wope::f32 amount, WeaponType weapon,
                      wope::Vec2 knockback, wope::Vec2 source_pos);
    void stun_enemy(entt::entity enemy, wope::f32 duration, wope::Vec2 knockback);
    void kick_door(entt::entity door_entity, wope::Vec2 kick_dir, bool by_player);
    void shatter_glass_tile(wope::i32 tx, wope::i32 ty, wope::Vec2 impact_dir);
    void fire_weapon(entt::entity shooter, bool is_player, WeaponType weapon, wope::Vec2 origin,
                     wope::Vec2 dir);
    bool throw_grenade(entt::entity thrower, bool is_player, wope::Vec2 origin, wope::Vec2 dir);
    entt::entity spawn_boss_rocket(entt::entity boss, wope::Vec2 origin, wope::Vec2 dir);

    entt::entity spawn_ground_weapon(wope::Vec2 pos, WeaponType weapon, wope::i32 ammo = -1);
    entt::entity spawn_thrown_weapon(wope::Vec2 pos, wope::Vec2 dir, WeaponType weapon,
                                     wope::i32 ammo, entt::entity thrower);
    entt::entity spawn_grenade_pickup(wope::Vec2 pos, wope::i32 count = 1);
    entt::entity spawn_enemy(const EnemySpawnSpec& spec);
    entt::entity spawn_door(const DoorSpawnSpec& spec);
    void spawn_decal(wope::Vec2 pos, DecalKind kind, wope::f32 rotation_rad = 0.0F,
                     wope::f32 scale = 1.0F);
    void spawn_particles(wope::Vec2 pos, wope::Color color_a, wope::Color color_b, wope::u32 count,
                         wope::f32 speed_min, wope::f32 speed_max, wope::f32 life_min,
                         wope::f32 life_max, wope::u8 max_size = 2U);
    void spawn_floating_text(wope::Vec2 pos, std::string_view text, wope::Color color,
                             wope::f32 life = 0.65F);

    void add_screen_shake(wope::f32 duration, wope::f32 intensity) noexcept;
    void add_hitstop(wope::f32 duration) noexcept;
    void set_damage_flash(wope::f32 duration) noexcept;
    void update_camera_and_fx(wope::f32 dt);

    void give_player_weapon(WeaponType weapon, wope::i32 ammo = -1);
    void set_player_grenades(wope::i32 count);

    void set_door_kicked_this_tick(bool kicked) noexcept { door_kicked_this_tick_ = kicked; }
    [[nodiscard]] bool door_kicked_this_tick() const noexcept { return door_kicked_this_tick_; }

    void emit_tracer(wope::Vec2 start, wope::Vec2 end, wope::Color color, wope::f32 life = 0.07F);
    void emit_melee_arc(wope::Vec2 origin, wope::f32 aim_angle, wope::f32 half_arc,
                        wope::f32 range, wope::Color color, bool is_bat);
    void emit_rocket_telegraph(wope::Vec2 start, wope::Vec2 end, wope::f32 lock_radius,
                               wope::f32 life, wope::f32 charge_progress = 0.0F);
    void emit_muzzle_flash(wope::Vec2 pos, wope::Vec2 dir, wope::f32 radius, wope::Color color);
    void emit_smoke_puff(wope::Vec2 pos, wope::Vec2 vel, wope::Color dark_col, wope::Color mid_col,
                         wope::Color light_col);

    /// Checks whether a closed, intact door currently blocks a world-space point or segment.
    [[nodiscard]] entt::entity find_blocking_door_at(wope::Vec2 pos, wope::f32 radius) const noexcept;
    [[nodiscard]] bool is_player_in_exit_zone() const noexcept;

private:
    void populate_level_entities();
    void trim_excess_decals();
    void trim_excess_particles();

    entt::registry registry_{};
    wope::EventBus events_{};
    wope::DeterministicRng rng_{};
    LevelGrid level_{};

    std::vector<std::unique_ptr<wope::ecs::ISystem>> systems_{};

    GameState game_state_{GameState::Title};
    wope::u32 level_index_{0U};
    wope::u32 tick_count_{0U};
    bool stage_enemies_cleared_{false};
    bool door_kicked_this_tick_{false};

    entt::entity player_entity_{entt::null};
    entt::entity boss_entity_{entt::null};

    FpcInputState current_input_{};
    ComboScoreState score_{};
    wope::ui::BannerState banner_{};

    // Camera & feel state (1:1 world pixel units).
    wope::Vec2 camera_top_left_{0.0F, 0.0F};
    wope::Vec2 camera_look_offset_{0.0F, 0.0F};
    wope::Vec2 camera_shake_offset_{0.0F, 0.0F};
    wope::f32 shake_timer_{0.0F};
    wope::f32 shake_max_duration_{0.0F};
    wope::f32 shake_intensity_{0.0F};
    wope::f32 hitstop_timer_{0.0F};
    wope::f32 damage_flash_timer_{0.0F};
    wope::f32 stage_clear_pulse_{0.0F};
    wope::i32 next_decal_order_{0};

    // Ephemeral timed VFX buffers.
    wope::fx::TimedFxBuffer<BulletTracerFx> tracers_{64U};
    wope::fx::TimedFxBuffer<MeleeArcFx> melee_arcs_{24U};
    wope::fx::TimedFxBuffer<RocketTelegraphFx> rocket_telegraphs_{16U};
    wope::fx::TimedFxBuffer<MuzzleFlashFx> muzzle_flashes_{32U};
    wope::fx::TimedFxBuffer<wope::fx::PulseRing2D> pulse_rings_{32U};
    wope::fx::TimedFxBuffer<wope::fx::Fireball2D> explosions_{24U};
    wope::fx::SmokePuffBuffer2D smoke_puffs_{128U};
};

}  // namespace florida_phone_call
