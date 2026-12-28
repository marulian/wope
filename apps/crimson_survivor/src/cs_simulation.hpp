#pragma once

/**
 * @file cs_simulation.hpp
 * @brief Headless deterministic ECS simulation for WOPE Crimson Survivor.
 */

#include <entt/entity/registry.hpp>
#include <vector>

#include "cs_arena.hpp"
#include "cs_components.hpp"
#include "cs_types.hpp"
#include "wope/core/events.hpp"
#include "wope/core/rng.hpp"
#include "wope/ecs/spatial_query.hpp"
#include "wope/renderer/effects.hpp"
#include "wope/renderer/render_types.hpp"

namespace crimson_survivor {

struct SpriteAtlasHandles {
    wope::TextureHandle tileset{};
    wope::TextureHandle heroes{};
    wope::TextureHandle enemies{};
    wope::TextureHandle bosses{};
    wope::TextureHandle props{};
    wope::TextureHandle icons{};
};

struct ComputedPlayerStats {
    wope::f32 might_mult{1.0F};
    wope::f32 cooldown_mult{1.0F};
    wope::f32 move_speed{76.0F};
    wope::f32 armor{0.0F};
    wope::f32 hp_regen{0.0F};
    wope::f32 pickup_radius{34.0F};
    wope::u32 bonus_amount{0U};
};

struct OrbitalVisualSnapshot {
    wope::Vec2 pos{0.0F, 0.0F};
    bool evolved{false};
};

struct GarlicVisualSnapshot {
    wope::Vec2 center{0.0F, 0.0F};
    wope::f32 radius{0.0F};
    bool evolved{false};
    bool active{false};
};

struct BossHudSnapshot {
    bool active{false};
    bool is_final_boss{false};
    wope::f32 hp{0.0F};
    wope::f32 max_hp{1.0F};
    wope::u8 phase{1U};
};

/// Owns and advances the ECS gameplay simulation for WOPE Crimson Survivor.
/// Designed to run both inside CrimsonSurvivorApp and headlessly inside CTest.
class CrimsonSimulation {
public:
    CrimsonSimulation(entt::registry& registry, wope::EventBus& events);

    void set_textures(const SpriteAtlasHandles& textures) noexcept { textures_ = textures; }

    /// Initializes the arena tilemap and transitions to Title screen (or starts a run directly).
    void initialize_world(wope::u64 rng_seed = 0xC81509A7ULL);
    void start_new_run(HeroId hero, wope::u64 rng_seed);

    /// Advances one fixed simulation step (typically 1/60s) when in GamePhase::Playing.
    void step(const PlayerInputState& input, wope::f32 dt);

    /// Applies the chosen upgrade card (0..choice_count-1) during GamePhase::LevelUp.
    bool select_upgrade(wope::u32 choice_index);

    /// Helpers useful for both runtime controls and unit tests.
    void toggle_pause();
    void set_phase(GamePhase phase);
    void trigger_banner(std::string_view text, wope::f32 duration, wope::Color color);

    // Direct test/debug spawn hooks.
    entt::entity spawn_enemy(EnemyKind kind, wope::Vec2 pos);
    entt::entity spawn_xp_gem(wope::Vec2 pos, XpGemTier tier, wope::u32 custom_xp = 0U);
    entt::entity spawn_pickup(wope::Vec2 pos, PickupKind kind);
    entt::entity spawn_torch(wope::Vec2 pos, wope::u32 slot_index);
    entt::entity spawn_destructible(DestructiblePropKind kind, wope::Vec2 pos,
                                    wope::u32 slot_index, bool is_torch_slot = false);
    void damage_destructible(entt::entity entity, wope::f32 amount);
    void grant_xp(wope::u32 amount);
    void grant_weapon_level(WeaponType weapon, wope::u8 level);
    void grant_passive_level(PassiveType passive, wope::u8 level);
    void open_level_up_draft();

    [[nodiscard]] ComputedPlayerStats compute_player_stats() const noexcept;
    [[nodiscard]] std::vector<OrbitalVisualSnapshot> active_orbitals() const;
    [[nodiscard]] GarlicVisualSnapshot active_garlic_aura() const noexcept;
    [[nodiscard]] BossHudSnapshot boss_hud() const noexcept;
    [[nodiscard]] wope::u32 active_enemy_count() const noexcept;
    [[nodiscard]] wope::u32 active_gem_count() const noexcept;
    [[nodiscard]] wope::u32 active_destructible_count() const noexcept;
    [[nodiscard]] wope::f32 compute_danger_vignette_intensity() const noexcept;
    [[nodiscard]] SpeedlinesSnapshot compute_speedlines_state() const noexcept;

    [[nodiscard]] entt::entity state_entity() const noexcept { return state_entity_; }
    [[nodiscard]] entt::entity player_entity() const noexcept { return player_entity_; }
    [[nodiscard]] entt::entity tilemap_entity() const noexcept { return tilemap_entity_; }
    [[nodiscard]] const ArenaLayout& arena() const noexcept { return arena_; }

    [[nodiscard]] const GameStateComponent& state() const;
    [[nodiscard]] GameStateComponent& state();
    [[nodiscard]] const PlayerComponent& player() const;
    [[nodiscard]] PlayerComponent& player();
    [[nodiscard]] const WeaponInventoryComponent& inventory() const;
    [[nodiscard]] WeaponInventoryComponent& inventory();

    // Ephemeral world-space VFX buffers rendered by WorldFxRenderSystem.
    [[nodiscard]] const wope::fx::ParticleBuffer& particles() const noexcept { return particles_; }
    [[nodiscard]] const wope::fx::FloatingTextBuffer& floating_text() const noexcept {
        return floating_text_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<SlashArcFx>& slash_fx() const noexcept {
        return slash_fx_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<LightningBoltFx>& lightning_fx() const noexcept {
        return lightning_fx_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<wope::fx::PulseRing2D>& pulse_rings()
        const noexcept {
        return pulse_rings_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<BossDashTelegraphFx>& dash_telegraphs()
        const noexcept {
        return dash_telegraphs_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<wope::fx::Fireball2D>& explosions()
        const noexcept {
        return explosions_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<wope::fx::RadialBurst2D>& radial_bursts()
        const noexcept {
        return radial_bursts_;
    }
    [[nodiscard]] const wope::fx::SmokePuffBuffer2D& smoke_puffs() const noexcept {
        return smoke_puffs_;
    }
    [[nodiscard]] const wope::fx::SmokePuffBuffer2D& crimson_smoke_puffs() const noexcept {
        return crimson_smoke_puffs_;
    }
    [[nodiscard]] const wope::fx::TimedFxBuffer<ImpactFlashFx>& impact_flashes() const noexcept {
        return impact_flashes_;
    }

private:
    void clear_run_entities();
    void update_player(const PlayerInputState& input, wope::f32 dt);
    void update_wave_director(wope::f32 dt);
    void update_weapons(wope::f32 dt);
    void update_projectiles(wope::f32 dt);
    void update_enemies(wope::f32 dt);
    void update_final_boss(entt::entity entity, EnemyComponent& enemy, BossComponent& boss,
                           wope::Vec2 player_pos, wope::f32 dt);
    void update_pickups_and_gems(wope::f32 dt);
    void update_destructibles(wope::f32 dt);
    void update_boss_danger_level(wope::f32 dt);
    void update_vfx(wope::f32 dt);

    void fire_whip(const ComputedPlayerStats& stats, wope::u8 level);
    void fire_magic_bolt(const ComputedPlayerStats& stats, wope::u8 level);
    void fire_knife_bolt(const ComputedPlayerStats& stats, wope::u8 level, wope::u32 shot_index);
    void pulse_garlic(const ComputedPlayerStats& stats, wope::u8 level);
    void update_orbitals(const ComputedPlayerStats& stats, wope::u8 level, wope::f32 dt);
    void fire_lightning(const ComputedPlayerStats& stats, wope::u8 level);

    void damage_enemy(entt::entity entity, wope::f32 amount, WeaponType source_weapon,
                      wope::Vec2 knockback_vec, bool is_crit, bool record_weapon_damage = true);
    void kill_enemy(entt::entity entity, const EnemyComponent& enemy, wope::Vec2 pos);
    void damage_player(wope::f32 raw_damage);
    void heal_player(wope::f32 amount);
    void begin_destructible_break(entt::entity entity);
    void detonate_cursed_barrel(wope::Vec2 center);
    void trigger_rosary_blast();
    void spawn_enemy_orb(wope::Vec2 origin, wope::Vec2 velocity, wope::f32 damage, bool from_boss);
    void emit_burst_particles(wope::Vec2 pos, wope::Color color, wope::u32 count,
                              wope::f32 speed_min, wope::f32 speed_max, wope::f32 life = 0.35F);
    void emit_smoke_plume(wope::Vec2 pos, wope::u32 count, wope::Color dark_col,
                          wope::Color mid_col, wope::Color light_col, wope::f32 life_min = 1.55F,
                          wope::f32 life_max = 2.45F, wope::f32 radius = 4.0F);
    void emit_impact_flash(wope::Vec2 pos, wope::Color color, wope::f32 radius = 7.0F);
    void trigger_speedlines(wope::f32 duration, wope::f32 intensity, wope::Color color);
    void push_damage_number(wope::Vec2 pos, wope::i32 value, wope::Color color, bool is_crit,
                            bool is_heal = false);
    void emit_sfx(SfxKind kind, wope::f32 pitch_scale = 1.0F);
    [[nodiscard]] wope::Vec2 pick_perimeter_spawn_pos(wope::f32 min_dist, wope::f32 max_dist);
    void merge_excess_gems();
    void build_upgrade_choices();

    entt::registry& reg_;
    wope::EventBus& events_;
    SpriteAtlasHandles textures_{};
    ArenaLayout arena_{};
    wope::DeterministicRng rng_{};
    wope::spatial::UniformGrid2D enemy_grid_{kArenaWidthF, kArenaHeightF, 48.0F};

    entt::entity state_entity_{entt::null};
    entt::entity tilemap_entity_{entt::null};
    entt::entity player_entity_{entt::null};

    wope::fx::ParticleBuffer particles_{340U};
    wope::fx::FloatingTextBuffer floating_text_{64U};
    wope::fx::TimedFxBuffer<SlashArcFx> slash_fx_{32U};
    wope::fx::TimedFxBuffer<LightningBoltFx> lightning_fx_{32U};
    wope::fx::TimedFxBuffer<wope::fx::PulseRing2D> pulse_rings_{48U};
    wope::fx::TimedFxBuffer<BossDashTelegraphFx> dash_telegraphs_{16U};
    wope::fx::TimedFxBuffer<wope::fx::Fireball2D> explosions_{32U};
    wope::fx::TimedFxBuffer<wope::fx::RadialBurst2D> radial_bursts_{48U};
    wope::fx::SmokePuffBuffer2D smoke_puffs_{140U};
    wope::fx::SmokePuffBuffer2D crimson_smoke_puffs_{60U};
    wope::fx::TimedFxBuffer<ImpactFlashFx> impact_flashes_{48U};

    // Reusable per-tick entity scratch buffers (zero steady-state heap allocations).
    std::vector<entt::entity> scratch_enemies_{};
    std::vector<entt::entity> scratch_props_{};
    std::vector<entt::entity> scratch_projectiles_{};
    std::vector<entt::entity> scratch_doomed_{};
};

}  // namespace crimson_survivor
