#include "cs_simulation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cs_art.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/sprite.hpp"
#include "wope/ecs/components/tag.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"

namespace crimson_survivor {

namespace {

constexpr wope::f32 kPlayerRadius = 5.5F;
constexpr wope::f32 kDashDuration = 0.16F;
constexpr wope::f32 kDashCooldown = 1.65F;
constexpr wope::f32 kDashSpeed = 245.0F;
constexpr wope::f32 kPlayerInvulnDuration = 0.42F;

[[nodiscard]] wope::Vec2 normalize_or_default(wope::Vec2 v,
                                              wope::Vec2 fallback = {1.0F, 0.0F}) noexcept {
    const wope::Vec2 n = wope::normalized(v);
    return wope::length_sq(n) > 1.0e-6F ? n : fallback;
}

[[nodiscard]] wope::RectF prop_source_rect(wope::u32 idx) noexcept {
    return wope::components::sprite_grid_rect(idx, kPropSheetCols, kPropSpriteSize,
                                              kPropSpriteSize);
}

[[nodiscard]] wope::Vec2 entity_center(const wope::components::TransformComponent& tf,
                                       wope::f32 half_size = 8.0F) noexcept {
    return wope::Vec2{tf.position.x + half_size, tf.position.y + half_size};
}

[[nodiscard]] std::string_view weapon_upgrade_detail(WeaponType type, wope::u32 target_lv) {
    if (target_lv == kEvolvedWeaponLevel) {
        switch (type) {
            case WeaponType::Whip:
                return "EVOLVE: CRIT LIFESTEAL WAVE";
            case WeaponType::MagicWand:
                return "EVOLVE: NONSTOP HOLY BOLTS";
            case WeaponType::Knife:
                return "EVOLVE: BLADE STORM STREAM";
            case WeaponType::Garlic:
                return "EVOLVE: DRAINING SOUL FIELD";
            case WeaponType::OrbitalBible:
                return "EVOLVE: PERMANENT VORTEX";
            case WeaponType::Lightning:
                return "EVOLVE: CHAIN THUNDER BLAST";
            default:
                return "WEAPON EVOLUTION";
        }
    }
    if (target_lv <= 1U) {
        return weapon_meta(type).short_desc;
    }
    switch (type) {
        case WeaponType::Whip:
            return target_lv == 2U ? "STRIKES FRONT & BACK" : "+AREA +DAMAGE -COOLDOWN";
        case WeaponType::MagicWand:
            return (target_lv == 2U || target_lv == 4U) ? "+1 ARCANE BOLT +DAMAGE"
                                                        : "+PIERCE -COOLDOWN";
        case WeaponType::Knife:
            return "+1 SILVER BLADE +DAMAGE";
        case WeaponType::Garlic:
            return "+AURA RADIUS +KNOCKBACK";
        case WeaponType::OrbitalBible:
            return (target_lv == 2U || target_lv == 3U || target_lv == 5U)
                       ? "+1 ORBITING GRIMOIRE"
                       : "+ORBIT SPEED +DURATION";
        case WeaponType::Lightning:
            return "+1 SKY STRIKE +BLAST AOE";
        default:
            return "+POWER";
    }
}

}  // namespace

CrimsonSimulation::CrimsonSimulation(entt::registry& registry, wope::EventBus& events)
    : reg_(registry), events_(events) {}

void CrimsonSimulation::initialize_world(wope::u64 rng_seed) {
    rng_ = wope::DeterministicRng{rng_seed};
    arena_ = build_gothic_arena();

    if (state_entity_ == entt::null || !reg_.valid(state_entity_)) {
        state_entity_ = reg_.create();
        reg_.emplace<wope::components::TagComponent>(state_entity_, "GameState");
        reg_.emplace<GameStateComponent>(state_entity_);
    }

    if (tilemap_entity_ == entt::null || !reg_.valid(tilemap_entity_)) {
        tilemap_entity_ = reg_.create();
        reg_.emplace<wope::components::TagComponent>(tilemap_entity_, "GothicArena");
        reg_.emplace<wope::components::TransformComponent>(tilemap_entity_);
        reg_.emplace<wope::components::TilemapComponent>(
            tilemap_entity_,
            wope::components::TilemapComponent{
                .width = arena_.width,
                .height = arena_.height,
                .tile_size = kTileSize,
                .tileset = textures_.tileset,
                .tileset_columns = kTilesetCols,
                .sort_layer = -100,
                .tiles = arena_.tiles,
                .solid_tiles = arena_.solid_flags,
            });
    } else {
        auto& tm = reg_.get<wope::components::TilemapComponent>(tilemap_entity_);
        tm.tileset = textures_.tileset;
        tm.tiles = arena_.tiles;
        tm.solid_tiles = arena_.solid_flags;
    }

    start_new_run(HeroId::Hunter, rng_seed);
    state().phase = GamePhase::Title;
}

void CrimsonSimulation::clear_run_entities() {
    auto destroy_all = [&](auto view) {
        std::vector<entt::entity> doomed{};
        for (auto e : view) {
            doomed.push_back(e);
        }
        for (auto e : doomed) {
            if (reg_.valid(e)) {
                reg_.destroy(e);
            }
        }
    };

    destroy_all(reg_.view<EnemyComponent>());
    destroy_all(reg_.view<ProjectileComponent>());
    destroy_all(reg_.view<EnemyProjectileComponent>());
    destroy_all(reg_.view<XpGemComponent>());
    destroy_all(reg_.view<PickupComponent>());
    destroy_all(reg_.view<DestructiblePropComponent>());

    if (player_entity_ != entt::null && reg_.valid(player_entity_)) {
        reg_.destroy(player_entity_);
        player_entity_ = entt::null;
    }

    particles_.clear();
    floating_text_.clear();
    slash_fx_.clear();
    lightning_fx_.clear();
    pulse_rings_.clear();
    dash_telegraphs_.clear();
    explosions_.clear();
    radial_bursts_.clear();
    smoke_puffs_.clear();
    impact_flashes_.clear();
}

void CrimsonSimulation::start_new_run(HeroId hero, wope::u64 rng_seed) {
    rng_ = wope::DeterministicRng{rng_seed};
    clear_run_entities();

    if (state_entity_ == entt::null || !reg_.valid(state_entity_)) {
        state_entity_ = reg_.create();
        reg_.emplace<wope::components::TagComponent>(state_entity_, "GameState");
        reg_.emplace<GameStateComponent>(state_entity_);
    }

    auto& gs = state();
    gs = GameStateComponent{};
    gs.phase = GamePhase::Playing;
    gs.selected_hero = hero;
    gs.spawn_timer = 0.65F;
    gs.swarm_timer = 14.0F;
    gs.torch_respawn_timer = 16.0F;
    gs.prop_respawn_timer = 14.0F;

    // Spawn player at center of gothic ritual plaza.
    const HeroSpec& spec = hero_spec(hero);
    player_entity_ = reg_.create();
    reg_.emplace<wope::components::TagComponent>(player_entity_, "Player");
    reg_.emplace<wope::components::TransformComponent>(
        player_entity_,
        wope::components::TransformComponent{
            .position = {arena_.player_spawn.x - 8.0F, arena_.player_spawn.y - 8.0F, 0.0F},
        });
    reg_.emplace<wope::components::SpriteComponent>(
        player_entity_,
        wope::components::SpriteComponent{
            .texture = textures_.heroes,
            .source_rect = {0.0F, static_cast<wope::f32>(static_cast<wope::u32>(hero) * 16U),
                            16.0F, 16.0F},
            .size = {16.0F, 16.0F},
            .sort_layer = 20,
            .visible = true,
        });
    reg_.emplace<wope::components::SpriteAnimationComponent>(
        player_entity_,
        wope::components::SpriteAnimationComponent{
            .current_frame = 0U,
            .frame_count = 2U,
            .frame_duration = 0.14F,
            .timer = 0.0F,
            .playing = false,
            .loop = true,
            .frame_width = 16,
            .frame_height = 16,
            .row = static_cast<wope::i32>(hero),
        });

    auto& p = reg_.emplace<PlayerComponent>(player_entity_);
    p.hero = hero;
    p.hp = spec.max_hp;
    p.max_hp = spec.max_hp;
    p.base_move_speed = spec.move_speed;
    p.base_might = spec.might_mult;
    p.base_cooldown = spec.cooldown_mult;
    p.base_armor = spec.armor;
    p.level = 1U;
    p.xp = 0U;
    p.xp_to_next = xp_required_for_level(1U);
    p.facing = {1.0F, 0.0F};

    auto& inv = reg_.emplace<WeaponInventoryComponent>(player_entity_);
    inv.weapon_levels[static_cast<wope::usize>(spec.starting_weapon)] = 1U;
    inv.weapon_cooldowns[static_cast<wope::usize>(spec.starting_weapon)] = 0.25F;

    // Spawn initial destructible torch braziers around the arena (10 of 14 slots active).
    for (wope::u32 i = 0U; i < static_cast<wope::u32>(arena_.torch_slots.size()); ++i) {
        if ((i % 3U) != 2U) {
            (void)spawn_torch(arena_.torch_slots[i], i);
        }
    }

    // Spawn abundant gothic destructible props (crates, explosive barrels, urns, gravestones).
    for (wope::u32 i = 0U; i < static_cast<wope::u32>(arena_.prop_slots.size()); ++i) {
        const auto& slot = arena_.prop_slots[i];
        (void)spawn_destructible(slot.kind, slot.pos, i, false);
    }

    // Snap any follow camera immediately onto the newly spawned player.
    auto cam_view = reg_.view<wope::components::CameraFollow2DComponent>();
    for (auto cam : cam_view) {
        auto& follow = cam_view.get<wope::components::CameraFollow2DComponent>(cam);
        follow.target = player_entity_;
        follow.target_center_offset = {8.0F, 8.0F};
        follow.snap_next_frame = true;
    }

    trigger_banner("SURVIVE UNTIL THE CRIMSON SOVEREIGN", 3.2F, wope::Color{246U, 204U, 68U, 255U});
}

void CrimsonSimulation::toggle_pause() {
    auto& gs = state();
    if (gs.phase == GamePhase::Playing) {
        gs.phase = GamePhase::Paused;
    } else if (gs.phase == GamePhase::Paused) {
        gs.phase = GamePhase::Playing;
    }
}

void CrimsonSimulation::set_phase(GamePhase phase) {
    state().phase = phase;
}

void CrimsonSimulation::trigger_banner(std::string_view text, wope::f32 duration,
                                       wope::Color color) {
    state().banner.show(text, duration, color);
}

ComputedPlayerStats CrimsonSimulation::compute_player_stats() const noexcept {
    ComputedPlayerStats stats{};
    if (player_entity_ == entt::null || !reg_.valid(player_entity_)) {
        return stats;
    }
    const auto& p = reg_.get<PlayerComponent>(player_entity_);
    const auto& inv = reg_.get<WeaponInventoryComponent>(player_entity_);

    const auto p_lv = [&](PassiveType t) -> wope::f32 {
        return static_cast<wope::f32>(inv.passive_levels[static_cast<wope::usize>(t)]);
    };

    stats.might_mult = p.base_might * (1.0F + 0.18F * p_lv(PassiveType::CrimsonMight));
    stats.cooldown_mult =
        std::max(0.35F, p.base_cooldown * (1.0F - 0.11F * p_lv(PassiveType::EmptyTome)));
    stats.move_speed = p.base_move_speed * (1.0F + 0.12F * p_lv(PassiveType::SwiftBoots));
    stats.armor = p.base_armor + 2.0F * p_lv(PassiveType::IronPlate);
    stats.hp_regen = 0.65F * p_lv(PassiveType::IronPlate);
    stats.pickup_radius = 36.0F * (1.0F + 0.40F * p_lv(PassiveType::Attractorb));
    stats.bonus_amount =
        static_cast<wope::u32>(inv.passive_levels[static_cast<wope::usize>(PassiveType::Duplicator)]);
    return stats;
}

void CrimsonSimulation::step(const PlayerInputState& input, wope::f32 dt) {
    if (dt <= 0.0F) {
        return;
    }
    auto& gs = state();

    gs.banner.update(dt);
    if (gs.lightning_flash_timer > 0.0F) {
        gs.lightning_flash_timer = std::max(0.0F, gs.lightning_flash_timer - dt);
    }
    if (gs.impact_flash_timer > 0.0F) {
        gs.impact_flash_timer = std::max(0.0F, gs.impact_flash_timer - dt);
    }
    if (gs.speedlines_timer > 0.0F) {
        gs.speedlines_timer = std::max(0.0F, gs.speedlines_timer - dt);
    }

    // Keep celebration explosions / VFX animating smoothly on Victory/GameOver screens.
    if (gs.phase != GamePhase::Playing) {
        if (gs.phase == GamePhase::Victory || gs.phase == GamePhase::GameOver) {
            update_vfx(dt);
        }
        return;
    }

    gs.elapsed_sec += dt;
    ++gs.tick_count;
    if (gs.xp_combo_timer > 0.0F) {
        gs.xp_combo_timer = std::max(0.0F, gs.xp_combo_timer - dt);
        if (gs.xp_combo_timer <= 0.0F) {
            gs.xp_combo_count = 0U;
        }
    }

    update_player(input, dt);
    update_wave_director(dt);
    update_weapons(dt);
    if (gs.phase != GamePhase::Playing) {
        update_vfx(dt);
        return;
    }
    update_projectiles(dt);
    if (gs.phase != GamePhase::Playing) {
        update_vfx(dt);
        return;
    }
    update_enemies(dt);
    if (gs.phase != GamePhase::Playing) {
        update_vfx(dt);
        return;
    }
    update_pickups_and_gems(dt);
    update_boss_danger_level(dt);
    update_vfx(dt);
}

void CrimsonSimulation::update_player(const PlayerInputState& input, wope::f32 dt) {
    auto& p = player();
    auto& tf = reg_.get<wope::components::TransformComponent>(player_entity_);
    auto& sprite = reg_.get<wope::components::SpriteComponent>(player_entity_);
    auto& anim = reg_.get<wope::components::SpriteAnimationComponent>(player_entity_);
    const auto& tm = reg_.get<wope::components::TilemapComponent>(tilemap_entity_);
    const ComputedPlayerStats stats = compute_player_stats();

    if (p.invuln_timer > 0.0F) {
        p.invuln_timer = std::max(0.0F, p.invuln_timer - dt);
    }
    if (p.hit_flash_timer > 0.0F) {
        p.hit_flash_timer = std::max(0.0F, p.hit_flash_timer - dt);
    }
    if (p.dash_cooldown > 0.0F) {
        p.dash_cooldown = std::max(0.0F, p.dash_cooldown - dt);
    }
    if (p.magnet_surge_timer > 0.0F) {
        p.magnet_surge_timer = std::max(0.0F, p.magnet_surge_timer - dt);
    }

    // Passive HP regeneration from Iron Plate.
    if (stats.hp_regen > 0.0F && p.hp < p.max_hp) {
        p.regen_accumulator += stats.hp_regen * dt;
        if (p.regen_accumulator >= 1.0F) {
            const wope::f32 heal_amt = std::floor(p.regen_accumulator);
            p.regen_accumulator -= heal_amt;
            p.hp = std::min(p.max_hp, p.hp + heal_amt);
        }
    }

    wope::Vec2 move = input.move_dir;
    const wope::f32 mag_sq = move.x * move.x + move.y * move.y;
    p.is_moving = mag_sq > 0.01F;
    if (p.is_moving) {
        const wope::f32 inv = 1.0F / std::sqrt(mag_sq);
        move.x *= inv;
        move.y *= inv;
        p.facing = move;
    }

    // Optional Dash evade with brief i-frames, radial launch flash, speedlines, and ember trail.
    if (input.dash_pressed && p.dash_cooldown <= 0.0F && p.dash_timer <= 0.0F) {
        p.dash_timer = kDashDuration;
        p.dash_cooldown = kDashCooldown;
        p.invuln_timer = std::max(p.invuln_timer, kDashDuration + 0.06F);
        p.dash_dir = p.is_moving ? move : p.facing;
        const wope::Color accent = hero_spec(p.hero).accent_color;
        const wope::Vec2 launch_pos = entity_center(tf);
        emit_sfx(SfxKind::Dash);
        emit_burst_particles(launch_pos, accent, 10U, 24.0F, 72.0F, 0.26F);
        radial_bursts_.push_back(RadialBurstFx{
            .center = launch_pos,
            .inner_r = 3.0F,
            .outer_r = 16.0F,
            .ray_count = 8U,
            .phase = std::atan2(p.dash_dir.y, p.dash_dir.x),
            .color = accent,
            .life = 0.14F,
            .max_life = 0.14F,
        });
        trigger_speedlines(0.24F, 0.78F, accent);
    }

    wope::Vec2 center = entity_center(tf);
    if (p.dash_timer > 0.0F) {
        p.dash_timer = std::max(0.0F, p.dash_timer - dt);
        center.x += p.dash_dir.x * kDashSpeed * dt;
        center.y += p.dash_dir.y * kDashSpeed * dt;
        if ((state().tick_count % 2U) == 0U) {
            particles_.emit(wope::fx::Particle{
                .pos = center,
                .vel = {-p.dash_dir.x * 18.0F, -p.dash_dir.y * 18.0F},
                .color = hero_spec(p.hero).accent_color,
                .life = 0.18F,
                .size = 2U,
            });
        }
    } else if (p.is_moving) {
        center.x += move.x * stats.move_speed * dt;
        center.y += move.y * stats.move_speed * dt;
    }

    center = wope::spatial::resolve_circle_tilemap(tm, center, kPlayerRadius);
    tf.position.x = center.x - 8.0F;
    tf.position.y = center.y - 8.0F;

    // Sprite facing & walk cycle animation.
    if (p.facing.x < -0.05F) {
        sprite.flip = wope::FlipMode::Horizontal;
    } else if (p.facing.x > 0.05F) {
        sprite.flip = wope::FlipMode::None;
    }

    anim.playing = p.is_moving || p.dash_timer > 0.0F;
    if (!anim.playing) {
        anim.current_frame = 0U;
        anim.timer = 0.0F;
        sprite.source_rect = {0.0F, static_cast<wope::f32>(anim.row * 16), 16.0F, 16.0F};
    }

    // Blink briefly during post-hit invulnerability.
    sprite.visible =
        (p.invuln_timer <= 0.0F || p.dash_timer > 0.0F || ((state().tick_count / 3U) % 2U) == 0U);
}

wope::Vec2 CrimsonSimulation::pick_perimeter_spawn_pos(wope::f32 min_dist, wope::f32 max_dist) {
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pcenter = entity_center(ptf);
    const auto& tm = reg_.get<wope::components::TilemapComponent>(tilemap_entity_);

    for (wope::u32 attempt = 0U; attempt < 10U; ++attempt) {
        const wope::f32 angle = rng_.next_unit_f32() * wope::kTwoPi;
        const wope::f32 dist = min_dist + rng_.next_unit_f32() * (max_dist - min_dist);
        wope::Vec2 candidate{
            pcenter.x + std::cos(angle) * dist,
            pcenter.y + std::sin(angle) * dist,
        };
        candidate.x = std::clamp(candidate.x, 32.0F, kArenaWidthF - 32.0F);
        candidate.y = std::clamp(candidate.y, 32.0F, kArenaHeightF - 32.0F);
        const wope::i32 tx = static_cast<wope::i32>(candidate.x / static_cast<wope::f32>(kTileSize));
        const wope::i32 ty = static_cast<wope::i32>(candidate.y / static_cast<wope::f32>(kTileSize));
        if (!tm.is_tile_solid(tx, ty)) {
            return candidate;
        }
    }
    return wope::Vec2{
        std::clamp(pcenter.x + min_dist, 40.0F, kArenaWidthF - 40.0F),
        std::clamp(pcenter.y, 40.0F, kArenaHeightF - 40.0F),
    };
}

void CrimsonSimulation::update_wave_director(wope::f32 dt) {
    auto& gs = state();
    const wope::f32 t = gs.elapsed_sec;

    // Update current wave index (0..6).
    const wope::u32 new_wave =
        gs.final_boss_spawned ? 6U : std::min<wope::u32>(5U, static_cast<wope::u32>(t / 30.0F));
    if (new_wave != gs.wave_index && new_wave <= 5U) {
        gs.wave_index = new_wave;
        switch (new_wave) {
            case 1U:
                trigger_banner("WAVE 2 - THE DEAD RISE", 2.4F, wope::Color{180U, 232U, 154U, 255U});
                break;
            case 2U:
                trigger_banner("WAVE 3 - PHANTOMS & CULTISTS", 2.4F,
                               wope::Color{170U, 206U, 255U, 255U});
                break;
            case 3U:
                trigger_banner("WAVE 4 - BLOOD WARDEN ARRIVES", 3.0F,
                               wope::Color{252U, 96U, 108U, 255U});
                break;
            case 4U:
                trigger_banner("WAVE 5 - IRON LEGION", 2.4F, wope::Color{246U, 204U, 68U, 255U});
                break;
            case 5U:
                trigger_banner("FINAL WAVE - CRIMSON ONSLAUGHT", 3.0F,
                               wope::Color{252U, 72U, 88U, 255U});
                break;
            default:
                break;
        }
    }

    // Spawn Mini-Boss (Blood Warden) at 90s.
    if (!gs.mini_boss_spawned && t >= kMiniBossTimeSec) {
        gs.mini_boss_spawned = true;
        const wope::Vec2 pos = pick_perimeter_spawn_pos(150.0F, 180.0F);
        (void)spawn_enemy(EnemyKind::MiniBoss, pos);
        emit_sfx(SfxKind::BossWarning);
        wope::components::trigger_camera_shake(reg_, 0.35F, 3.0F);
        pulse_rings_.push_back(PulseRingFx{
            .center = pos,
            .radius = 52.0F,
            .color = wope::Color{246U, 88U, 96U, 255U},
            .life = 0.38F,
            .max_life = 0.38F,
        });
        emit_smoke_plume(pos, 5U, wope::Color{38U, 20U, 28U, 255U},
                         wope::Color{96U, 36U, 48U, 255U}, wope::Color{172U, 108U, 118U, 255U},
                         1.40F, 2.00F, 4.5F);
        trigger_banner("MINI-BOSS: BLOOD WARDEN!", 3.2F, wope::Color{252U, 84U, 96U, 255U});
    }

    // Spawn Final Boss (Lord Malakor) at 180s!
    if (!gs.final_boss_spawned && t >= kFinalBossTimeSec) {
        gs.final_boss_spawned = true;
        gs.wave_index = 6U;
        const wope::Vec2 pos = pick_perimeter_spawn_pos(145.0F, 175.0F);
        gs.final_boss_entity = spawn_enemy(EnemyKind::FinalBoss, pos);
        gs.lightning_flash_timer = 0.55F;
        emit_sfx(SfxKind::BossWarning, 0.82F);
        wope::components::trigger_camera_shake(reg_, 0.60F, 5.0F);
        pulse_rings_.push_back(PulseRingFx{
            .center = pos,
            .radius = 78.0F,
            .color = wope::Color{240U, 44U, 68U, 255U},
            .life = 0.45F,
            .max_life = 0.45F,
        });
        radial_bursts_.push_back(RadialBurstFx{
            .center = pos,
            .inner_r = 10.0F,
            .outer_r = 44.0F,
            .ray_count = 14U,
            .phase = 0.2F,
            .color = wope::Color{252U, 198U, 72U, 255U},
            .life = 0.30F,
            .max_life = 0.30F,
        });
        emit_smoke_plume(pos, 7U, wope::Color{32U, 16U, 24U, 255U},
                         wope::Color{98U, 30U, 46U, 255U}, wope::Color{178U, 114U, 128U, 255U},
                         1.65F, 2.35F, 5.0F);
        trigger_speedlines(0.50F, 0.62F, wope::Color{246U, 68U, 86U, 255U});
        trigger_banner("FINAL BOSS: LORD MALAKOR AWAKENS!", 4.0F,
                       wope::Color{255U, 64U, 82U, 255U});
    }

    // Periodic torch brazier replenishment so players can always hunt for heals/magnets/rosaries.
    gs.torch_respawn_timer -= dt;
    if (gs.torch_respawn_timer <= 0.0F) {
        gs.torch_respawn_timer = 15.0F;
        std::array<bool, kMaxTorches> occupied{};
        wope::u32 torch_count = 0U;
        auto dview = reg_.view<DestructiblePropComponent>();
        for (auto e : dview) {
            const auto& dp = dview.get<DestructiblePropComponent>(e);
            if (!dp.is_torch_slot) {
                continue;
            }
            if (dp.spawn_slot < kMaxTorches) {
                occupied[dp.spawn_slot] = true;
            }
            if (dp.state == DestructibleState::Intact || dp.state == DestructibleState::Damaged) {
                ++torch_count;
            }
        }
        if (torch_count < 10U) {
            const wope::u32 start = rng_.next_range(kMaxTorches);
            for (wope::u32 offset = 0U; offset < kMaxTorches; ++offset) {
                const wope::u32 slot = (start + offset) % kMaxTorches;
                if (!occupied[slot] && slot < arena_.torch_slots.size()) {
                    (void)spawn_torch(arena_.torch_slots[slot], slot);
                    break;
                }
            }
        }
    }

    // Periodic replenishment of gothic environment destructibles (crates, barrels, urns, graves).
    gs.prop_respawn_timer -= dt;
    if (gs.prop_respawn_timer <= 0.0F) {
        gs.prop_respawn_timer = 13.0F;
        std::array<bool, kMaxDestructibleProps> occupied{};
        wope::u32 prop_count = 0U;
        auto dview = reg_.view<DestructiblePropComponent>();
        for (auto e : dview) {
            const auto& dp = dview.get<DestructiblePropComponent>(e);
            if (dp.is_torch_slot) {
                continue;
            }
            if (dp.spawn_slot < kMaxDestructibleProps) {
                occupied[dp.spawn_slot] = true;
            }
            if (dp.state == DestructibleState::Intact || dp.state == DestructibleState::Damaged) {
                ++prop_count;
            }
        }
        if (prop_count < 22U && !arena_.prop_slots.empty()) {
            const wope::u32 slot_cap =
                std::min<wope::u32>(kMaxDestructibleProps, static_cast<wope::u32>(arena_.prop_slots.size()));
            const wope::u32 start = rng_.next_range(slot_cap);
            for (wope::u32 offset = 0U; offset < slot_cap; ++offset) {
                const wope::u32 slot = (start + offset) % slot_cap;
                if (!occupied[slot]) {
                    const auto& ps = arena_.prop_slots[slot];
                    (void)spawn_destructible(ps.kind, ps.pos, slot, false);
                    break;
                }
            }
        }
    }

    // Periodic swarm bursts (Bat flocks, Werewolf hunting packs, Infernal Skull rings).
    if (!gs.final_boss_spawned) {
        gs.swarm_timer -= dt;
        if (gs.swarm_timer <= 0.0F) {
            gs.swarm_timer = std::max(14.0F, 24.0F - static_cast<wope::f32>(gs.wave_index) * 1.8F);
            const wope::u32 active = active_enemy_count();
            if (active + 10U <= kMaxActiveEnemies) {
                const wope::Vec2 flock_center = pick_perimeter_spawn_pos(165.0F, 195.0F);
                EnemyKind swarm_kind = EnemyKind::Bat;
                wope::u32 flock_size = 7U + gs.wave_index;
                if (gs.wave_index >= 2U) {
                    const wope::u32 sroll = rng_.next_range(3U);
                    if (sroll == 1U) {
                        swarm_kind = EnemyKind::Werewolf;
                        flock_size = 4U + gs.wave_index / 2U;
                    } else if (sroll == 2U) {
                        swarm_kind = EnemyKind::InfernalSkull;
                        flock_size = 5U + gs.wave_index / 2U;
                    }
                }
                for (wope::u32 i = 0U; i < flock_size; ++i) {
                    const wope::f32 angle =
                        (static_cast<wope::f32>(i) / static_cast<wope::f32>(flock_size)) *
                        wope::kTwoPi;
                    const wope::Vec2 offset{std::cos(angle) * 18.0F, std::sin(angle) * 18.0F};
                    (void)spawn_enemy(swarm_kind,
                                      {std::clamp(flock_center.x + offset.x, 32.0F,
                                                  kArenaWidthF - 32.0F),
                                       std::clamp(flock_center.y + offset.y, 32.0F,
                                                  kArenaHeightF - 32.0F)});
                }
            }
        }
    }

    // Standard continuous horde spawner.
    gs.spawn_timer -= dt;
    if (gs.spawn_timer > 0.0F) {
        return;
    }

    const wope::u32 active = active_enemy_count();
    if (active >= kMaxActiveEnemies) {
        gs.spawn_timer = 0.5F;
        return;
    }

    // During final boss, keep light pressure so the boss mechanics shine.
    if (gs.final_boss_spawned) {
        gs.spawn_timer = 3.2F;
        if (active < 18U) {
            const wope::u32 roll = rng_.next_range(100U);
            EnemyKind kind = EnemyKind::Bat;
            if (roll < 30U) {
                kind = EnemyKind::Bat;
            } else if (roll < 55U) {
                kind = EnemyKind::Werewolf;
            } else if (roll < 75U) {
                kind = EnemyKind::InfernalSkull;
            } else if (roll < 90U) {
                kind = EnemyKind::Cultist;
            } else {
                kind = EnemyKind::VampireSpawn;
            }
            (void)spawn_enemy(kind, pick_perimeter_spawn_pos(165.0F, 210.0F));
        }
        return;
    }

    // Escalate spawn rate and group size across waves 0..5.
    const wope::f32 base_interval = std::max(0.32F, 1.05F - t * 0.0040F);
    gs.spawn_timer = base_interval;
    const wope::u32 batch = 1U + (gs.wave_index >= 2U ? 1U : 0U) + (gs.wave_index >= 4U ? 1U : 0U);

    for (wope::u32 i = 0U; i < batch; ++i) {
        if (active_enemy_count() >= kMaxActiveEnemies) {
            break;
        }
        const wope::u32 roll = rng_.next_range(100U);
        EnemyKind kind = EnemyKind::Bat;
        switch (gs.wave_index) {
            case 0U:
                if (roll < 48U) {
                    kind = EnemyKind::Bat;
                } else if (roll < 86U) {
                    kind = EnemyKind::Skeleton;
                } else {
                    kind = EnemyKind::Werewolf;
                }
                break;
            case 1U:
                if (roll < 22U) {
                    kind = EnemyKind::Bat;
                } else if (roll < 48U) {
                    kind = EnemyKind::Skeleton;
                } else if (roll < 72U) {
                    kind = EnemyKind::Zombie;
                } else if (roll < 88U) {
                    kind = EnemyKind::Werewolf;
                } else {
                    kind = EnemyKind::BloatFiend;
                }
                break;
            case 2U:
                if (roll < 16U) {
                    kind = EnemyKind::Zombie;
                } else if (roll < 34U) {
                    kind = EnemyKind::Ghost;
                } else if (roll < 52U) {
                    kind = EnemyKind::Cultist;
                } else if (roll < 68U) {
                    kind = EnemyKind::BloatFiend;
                } else if (roll < 86U) {
                    kind = EnemyKind::InfernalSkull;
                } else {
                    kind = EnemyKind::Gargoyle;
                }
                break;
            case 3U:
                if (roll < 16U) {
                    kind = EnemyKind::Werewolf;
                } else if (roll < 32U) {
                    kind = EnemyKind::Ghost;
                } else if (roll < 48U) {
                    kind = EnemyKind::Cultist;
                } else if (roll < 64U) {
                    kind = EnemyKind::BloatFiend;
                } else if (roll < 78U) {
                    kind = EnemyKind::Gargoyle;
                } else if (roll < 90U) {
                    kind = EnemyKind::Knight;
                } else {
                    kind = EnemyKind::Necromancer;
                }
                break;
            case 4U:
                if (roll < 14U) {
                    kind = EnemyKind::Werewolf;
                } else if (roll < 28U) {
                    kind = EnemyKind::BloatFiend;
                } else if (roll < 44U) {
                    kind = EnemyKind::InfernalSkull;
                } else if (roll < 60U) {
                    kind = EnemyKind::Gargoyle;
                } else if (roll < 76U) {
                    kind = EnemyKind::Knight;
                } else if (roll < 88U) {
                    kind = EnemyKind::Necromancer;
                } else {
                    kind = EnemyKind::VampireSpawn;
                }
                break;
            default:
                if (roll < 12U) {
                    kind = EnemyKind::Werewolf;
                } else if (roll < 24U) {
                    kind = EnemyKind::BloatFiend;
                } else if (roll < 38U) {
                    kind = EnemyKind::InfernalSkull;
                } else if (roll < 52U) {
                    kind = EnemyKind::Cultist;
                } else if (roll < 66U) {
                    kind = EnemyKind::Gargoyle;
                } else if (roll < 78U) {
                    kind = EnemyKind::Knight;
                } else if (roll < 89U) {
                    kind = EnemyKind::Necromancer;
                } else {
                    kind = EnemyKind::VampireSpawn;
                }
                break;
        }
        (void)spawn_enemy(kind, pick_perimeter_spawn_pos(165.0F, 215.0F));
    }
}

entt::entity CrimsonSimulation::spawn_enemy(EnemyKind kind, wope::Vec2 pos) {
    const wope::f32 time_scale = 1.0F + state().elapsed_sec / 240.0F;
    const auto e = reg_.create();
    auto& ec = reg_.emplace<EnemyComponent>(e);
    ec.kind = kind;

    wope::f32 sprite_size = 16.0F;
    wope::TextureHandle tex = textures_.enemies;
    wope::i32 anim_row = static_cast<wope::i32>(kind);
    wope::i32 sort_layer = 14;

    switch (kind) {
        case EnemyKind::Bat:
            ec.max_hp = 12.0F * time_scale;
            ec.move_speed = 54.0F;
            ec.contact_damage = 7.0F;
            ec.radius = 5.5F;
            ec.knockback_resist = 0.0F;
            ec.drop_tier = XpGemTier::Blue;
            break;
        case EnemyKind::Skeleton:
            ec.max_hp = 24.0F * time_scale;
            ec.move_speed = 38.0F;
            ec.contact_damage = 10.0F;
            ec.radius = 6.0F;
            ec.knockback_resist = 0.15F;
            ec.drop_tier = XpGemTier::Blue;
            break;
        case EnemyKind::Zombie:
            ec.max_hp = 46.0F * time_scale;
            ec.move_speed = 28.0F;
            ec.contact_damage = 13.0F;
            ec.radius = 6.5F;
            ec.knockback_resist = 0.45F;
            ec.drop_tier = XpGemTier::Green;
            break;
        case EnemyKind::Ghost:
            ec.max_hp = 30.0F * time_scale;
            ec.move_speed = 44.0F;
            ec.contact_damage = 12.0F;
            ec.radius = 6.0F;
            ec.knockback_resist = 0.20F;
            ec.passes_walls = true;
            ec.drop_tier = XpGemTier::Green;
            sort_layer = 16;
            break;
        case EnemyKind::Cultist:
            ec.max_hp = 34.0F * time_scale;
            ec.move_speed = 34.0F;
            ec.contact_damage = 11.0F;
            ec.radius = 6.0F;
            ec.knockback_resist = 0.25F;
            ec.ai_timer = 1.4F + rng_.next_unit_f32() * 1.2F;
            ec.drop_tier = XpGemTier::Green;
            break;
        case EnemyKind::Knight:
            ec.max_hp = 92.0F * time_scale;
            ec.move_speed = 32.0F;
            ec.contact_damage = 18.0F;
            ec.radius = 7.5F;
            ec.knockback_resist = 0.72F;
            ec.ai_timer = 2.6F;
            ec.drop_tier = XpGemTier::Red;
            sort_layer = 15;
            break;
        case EnemyKind::Werewolf:
            ec.max_hp = 40.0F * time_scale;
            ec.move_speed = 58.0F;
            ec.contact_damage = 14.0F;
            ec.radius = 6.5F;
            ec.knockback_resist = 0.25F;
            ec.ai_phase = rng_.next_unit_f32() * wope::kTwoPi;
            ec.drop_tier = XpGemTier::Green;
            sort_layer = 15;
            break;
        case EnemyKind::BloatFiend:
            ec.max_hp = 38.0F * time_scale;
            ec.move_speed = 32.0F;
            ec.contact_damage = 12.0F;
            ec.radius = 7.0F;
            ec.knockback_resist = 0.35F;
            ec.drop_tier = XpGemTier::Green;
            break;
        case EnemyKind::Gargoyle:
            ec.max_hp = 76.0F * time_scale;
            ec.move_speed = 40.0F;
            ec.contact_damage = 16.0F;
            ec.radius = 7.0F;
            ec.knockback_resist = 0.65F;
            ec.passes_walls = true;
            ec.ai_timer = 2.4F + rng_.next_unit_f32() * 1.0F;
            ec.drop_tier = XpGemTier::Red;
            sort_layer = 16;
            break;
        case EnemyKind::Necromancer:
            ec.max_hp = 58.0F * time_scale;
            ec.move_speed = 26.0F;
            ec.contact_damage = 12.0F;
            ec.radius = 6.5F;
            ec.knockback_resist = 0.40F;
            ec.ai_timer = 2.6F + rng_.next_unit_f32() * 1.4F;
            ec.drop_tier = XpGemTier::Red;
            sort_layer = 15;
            break;
        case EnemyKind::VampireSpawn:
            ec.max_hp = 64.0F * time_scale;
            ec.move_speed = 48.0F;
            ec.contact_damage = 16.0F;
            ec.radius = 6.5F;
            ec.knockback_resist = 0.45F;
            ec.ai_timer = 2.2F + rng_.next_unit_f32() * 1.0F;
            ec.ai_phase = rng_.next_range(2U) == 0U ? 1.0F : -1.0F;
            ec.drop_tier = XpGemTier::Red;
            sort_layer = 16;
            break;
        case EnemyKind::InfernalSkull:
            ec.max_hp = 26.0F * time_scale;
            ec.move_speed = 62.0F;
            ec.contact_damage = 13.0F;
            ec.radius = 5.5F;
            ec.knockback_resist = 0.10F;
            ec.passes_walls = true;
            ec.ai_timer = 1.8F + rng_.next_unit_f32() * 1.0F;
            ec.ai_phase = rng_.next_range(2U) == 0U ? 1.0F : -1.0F;
            ec.drop_tier = XpGemTier::Green;
            sort_layer = 17;
            break;
        case EnemyKind::MiniBoss:
            ec.max_hp = 680.0F;
            ec.move_speed = 42.0F;
            ec.contact_damage = 22.0F;
            ec.radius = 11.0F;
            ec.knockback_resist = 0.90F;
            ec.ai_timer = 2.0F;
            ec.drop_tier = XpGemTier::Red;
            ec.is_boss = true;
            sprite_size = 32.0F;
            tex = textures_.bosses;
            anim_row = 0;
            sort_layer = 18;
            break;
        case EnemyKind::FinalBoss:
            ec.max_hp = 2400.0F;
            ec.move_speed = 46.0F;
            ec.contact_damage = 28.0F;
            ec.radius = 13.5F;
            ec.knockback_resist = 0.96F;
            ec.drop_tier = XpGemTier::Red;
            ec.is_boss = true;
            sprite_size = 32.0F;
            tex = textures_.bosses;
            anim_row = 1;
            sort_layer = 19;
            reg_.emplace<BossComponent>(e);
            break;
        default:
            break;
    }

    ec.hp = ec.max_hp;
    if (!ec.passes_walls && tilemap_entity_ != entt::null && reg_.valid(tilemap_entity_)) {
        const auto& tm = reg_.get<wope::components::TilemapComponent>(tilemap_entity_);
        pos = wope::spatial::resolve_circle_tilemap(tm, pos, ec.radius);
    } else {
        pos.x = std::clamp(pos.x, 20.0F, kArenaWidthF - 20.0F);
        pos.y = std::clamp(pos.y, 20.0F, kArenaHeightF - 20.0F);
    }
    const wope::f32 half = sprite_size * 0.5F;
    reg_.emplace<wope::components::TransformComponent>(
        e, wope::components::TransformComponent{.position = {pos.x - half, pos.y - half, 0.0F}});
    reg_.emplace<wope::components::SpriteComponent>(
        e, wope::components::SpriteComponent{
               .texture = tex,
               .source_rect = {0.0F, static_cast<wope::f32>(anim_row) * sprite_size, sprite_size,
                               sprite_size},
               .size = {sprite_size, sprite_size},
               .sort_layer = sort_layer,
               .visible = true,
           });
    const bool fast_anim = (kind == EnemyKind::Bat || kind == EnemyKind::Werewolf ||
                            kind == EnemyKind::InfernalSkull);
    reg_.emplace<wope::components::SpriteAnimationComponent>(
        e, wope::components::SpriteAnimationComponent{
               .current_frame = 0U,
               .frame_count = 2U,
               .frame_duration = fast_anim ? 0.12F : 0.22F,
               .timer = rng_.next_unit_f32() * 0.2F,
               .playing = true,
               .loop = true,
               .frame_width = static_cast<wope::i32>(sprite_size),
               .frame_height = static_cast<wope::i32>(sprite_size),
               .row = anim_row,
           });
    return e;
}

void CrimsonSimulation::update_weapons(wope::f32 dt) {
    auto& inv = inventory();
    const ComputedPlayerStats stats = compute_player_stats();

    // 1. Crimson Whip / Bloody Tear
    {
        const wope::usize idx = static_cast<wope::usize>(WeaponType::Whip);
        const wope::u8 lv = inv.weapon_levels[idx];
        if (lv > 0U) {
            inv.weapon_cooldowns[idx] -= dt;
            if (inv.weapon_cooldowns[idx] <= 0.0F) {
                fire_whip(stats, lv);
                const wope::f32 base_cd =
                    (lv >= kEvolvedWeaponLevel)
                        ? 0.68F
                        : std::max(0.82F, 1.25F - 0.10F * static_cast<wope::f32>(lv - 1U));
                inv.weapon_cooldowns[idx] = base_cd * stats.cooldown_mult;
            }
        }
    }

    // 2. Magic Wand / Holy Wand (supports rapid burst volley)
    {
        const wope::usize idx = static_cast<wope::usize>(WeaponType::MagicWand);
        const wope::u8 lv = inv.weapon_levels[idx];
        if (lv > 0U) {
            if (inv.wand_burst_remaining > 0U) {
                inv.wand_burst_timer -= dt;
                if (inv.wand_burst_timer <= 0.0F) {
                    fire_magic_bolt(stats, lv);
                    --inv.wand_burst_remaining;
                    inv.wand_burst_timer = 0.075F;
                }
            } else {
                inv.weapon_cooldowns[idx] -= dt;
                if (inv.weapon_cooldowns[idx] <= 0.0F) {
                    const wope::u32 count =
                        (lv >= kEvolvedWeaponLevel)
                            ? (2U + stats.bonus_amount)
                            : (1U + (lv >= 2U ? 1U : 0U) + (lv >= 4U ? 1U : 0U) +
                               stats.bonus_amount);
                    fire_magic_bolt(stats, lv);
                    inv.wand_burst_remaining =
                        static_cast<wope::u8>(count > 1U ? count - 1U : 0U);
                    inv.wand_burst_timer = 0.075F;
                    const wope::f32 base_cd =
                        (lv >= kEvolvedWeaponLevel)
                            ? 0.24F
                            : std::max(0.62F, 1.05F - 0.10F * static_cast<wope::f32>(lv - 1U));
                    inv.weapon_cooldowns[idx] = base_cd * stats.cooldown_mult;
                }
            }
        }
    }

    // 3. Silver Knife / Thousand Edge (facing directional rapid barrage)
    {
        const wope::usize idx = static_cast<wope::usize>(WeaponType::Knife);
        const wope::u8 lv = inv.weapon_levels[idx];
        if (lv > 0U) {
            if (inv.knife_burst_remaining > 0U) {
                inv.knife_burst_timer -= dt;
                if (inv.knife_burst_timer <= 0.0F) {
                    fire_knife_bolt(stats, lv, inv.knife_burst_remaining);
                    --inv.knife_burst_remaining;
                    inv.knife_burst_timer = 0.055F;
                }
            } else {
                inv.weapon_cooldowns[idx] -= dt;
                if (inv.weapon_cooldowns[idx] <= 0.0F) {
                    const wope::u32 count =
                        (lv >= kEvolvedWeaponLevel)
                            ? (3U + stats.bonus_amount)
                            : (2U + static_cast<wope::u32>(lv - 1U) + stats.bonus_amount);
                    fire_knife_bolt(stats, lv, 0U);
                    inv.knife_burst_remaining =
                        static_cast<wope::u8>(count > 1U ? count - 1U : 0U);
                    inv.knife_burst_timer = 0.055F;
                    const wope::f32 base_cd =
                        (lv >= kEvolvedWeaponLevel)
                            ? 0.20F
                            : std::max(0.54F, 0.90F - 0.08F * static_cast<wope::f32>(lv - 1U));
                    inv.weapon_cooldowns[idx] = base_cd * stats.cooldown_mult;
                }
            }
        }
    }

    // 4. Garlic Aura / Soul Eater
    {
        const wope::usize idx = static_cast<wope::usize>(WeaponType::Garlic);
        const wope::u8 lv = inv.weapon_levels[idx];
        if (lv > 0U) {
            inv.weapon_cooldowns[idx] -= dt;
            if (inv.weapon_cooldowns[idx] <= 0.0F) {
                pulse_garlic(stats, lv);
                const wope::f32 base_cd =
                    (lv >= kEvolvedWeaponLevel)
                        ? 0.30F
                        : std::max(0.38F, 0.62F - 0.055F * static_cast<wope::f32>(lv - 1U));
                inv.weapon_cooldowns[idx] = base_cd * stats.cooldown_mult;
            }
        }
    }

    // 5. Orbital Grimoire / Unholy Vespers
    {
        const wope::usize idx = static_cast<wope::usize>(WeaponType::OrbitalBible);
        const wope::u8 lv = inv.weapon_levels[idx];
        if (lv > 0U) {
            update_orbitals(stats, lv, dt);
        }
    }

    // 6. Storm Ring (Lightning) / Thunder Loop
    {
        const wope::usize idx = static_cast<wope::usize>(WeaponType::Lightning);
        const wope::u8 lv = inv.weapon_levels[idx];
        if (lv > 0U) {
            inv.weapon_cooldowns[idx] -= dt;
            if (inv.weapon_cooldowns[idx] <= 0.0F) {
                fire_lightning(stats, lv);
                const wope::f32 base_cd =
                    (lv >= kEvolvedWeaponLevel)
                        ? 0.92F
                        : std::max(1.22F, 2.05F - 0.20F * static_cast<wope::f32>(lv - 1U));
                inv.weapon_cooldowns[idx] = base_cd * stats.cooldown_mult;
            }
        }
    }
}

void CrimsonSimulation::fire_whip(const ComputedPlayerStats& stats, wope::u8 level) {
    const auto& p = player();
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    const bool evolved = level >= kEvolvedWeaponLevel;
    const wope::f32 facing_x = p.facing.x < -0.05F ? -1.0F : 1.0F;

    const wope::f32 half_w =
        evolved ? 46.0F : (29.0F + 3.5F * static_cast<wope::f32>(level - 1U));
    const wope::f32 half_h =
        evolved ? 15.0F : (10.0F + 1.5F * static_cast<wope::f32>(level - 1U));
    const wope::f32 base_dmg =
        (evolved ? 54.0F : (20.0F + 7.5F * static_cast<wope::f32>(level - 1U))) * stats.might_mult;

    // Build list of slash offsets: front, back (Lv 2+), extra vertical stack (Lv 4+ or Duplicator).
    struct SlashBox {
        wope::Vec2 center{};
        wope::f32 dir_x{1.0F};
    };
    std::vector<SlashBox> boxes{};
    boxes.push_back({{pc.x + facing_x * (half_w * 0.85F), pc.y}, facing_x});
    if (level >= 2U || evolved) {
        boxes.push_back({{pc.x - facing_x * (half_w * 0.85F), pc.y - 4.0F}, -facing_x});
    }
    const wope::u32 extra = (level >= 4U ? 1U : 0U) + (evolved ? 1U : 0U) + stats.bonus_amount;
    for (wope::u32 i = 0U; i < extra && i < 2U; ++i) {
        const wope::f32 dy = (i == 0U) ? -14.0F : 14.0F;
        const wope::f32 dx = (i == 0U) ? facing_x : -facing_x;
        boxes.push_back({{pc.x + dx * (half_w * 0.85F), pc.y + dy}, dx});
    }

    emit_sfx(SfxKind::WhipSlash, evolved ? 0.88F : 1.0F);

    bool healed_this_swing = false;
    std::vector<entt::entity> enemies{};
    for (auto e : reg_.view<EnemyComponent>()) {
        enemies.push_back(e);
    }
    std::vector<entt::entity> props{};
    for (auto t : reg_.view<DestructiblePropComponent>()) {
        const auto& dp = reg_.get<DestructiblePropComponent>(t);
        if (dp.state == DestructibleState::Intact || dp.state == DestructibleState::Damaged) {
            props.push_back(t);
        }
    }

    for (const auto& box : boxes) {
        slash_fx_.push_back(SlashArcFx{
            .origin = box.center,
            .dir_x = box.dir_x,
            .half_width = half_w,
            .half_height = half_h,
            .life = 0.18F,
            .max_life = 0.18F,
            .evolved = evolved,
        });

        for (auto e : enemies) {
            if (!reg_.valid(e)) {
                continue;
            }
            const auto& ec = reg_.get<EnemyComponent>(e);
            const auto& etf = reg_.get<wope::components::TransformComponent>(e);
            const wope::f32 half_s = ec.is_boss ? 16.0F : 8.0F;
            const wope::Vec2 ec_pos = entity_center(etf, half_s);
            if (std::abs(ec_pos.x - box.center.x) <= half_w + ec.radius &&
                std::abs(ec_pos.y - box.center.y) <= half_h + ec.radius) {
                const bool crit = rng_.next_unit_f32() < (evolved ? 0.35F : 0.12F);
                const wope::f32 dmg = crit ? base_dmg * 1.65F : base_dmg;
                damage_enemy(e, dmg, WeaponType::Whip, {box.dir_x * 95.0F, 0.0F}, crit);
                if (evolved && crit && !healed_this_swing) {
                    heal_player(2.0F);
                    healed_this_swing = true;
                }
            }
        }

        for (auto t : props) {
            if (!reg_.valid(t)) {
                continue;
            }
            const auto& dp = reg_.get<DestructiblePropComponent>(t);
            if (dp.state != DestructibleState::Intact && dp.state != DestructibleState::Damaged) {
                continue;
            }
            const auto& ttf = reg_.get<wope::components::TransformComponent>(t);
            const wope::Vec2 tc = entity_center(ttf);
            if (std::abs(tc.x - box.center.x) <= half_w + dp.radius &&
                std::abs(tc.y - box.center.y) <= half_h + dp.radius) {
                damage_destructible(t, base_dmg);
            }
        }
    }
}

void CrimsonSimulation::fire_magic_bolt(const ComputedPlayerStats& stats, wope::u8 level) {
    const auto& p = player();
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    const bool evolved = level >= kEvolvedWeaponLevel;

    // Find nearest enemy within targeting range.
    wope::Vec2 dir = p.facing;
    wope::f32 best_dist_sq = 240.0F * 240.0F;
    auto view = reg_.view<EnemyComponent, wope::components::TransformComponent>();
    for (auto e : view) {
        const auto& ec = view.get<EnemyComponent>(e);
        const auto& etf = view.get<wope::components::TransformComponent>(e);
        const wope::Vec2 ep = entity_center(etf, ec.is_boss ? 16.0F : 8.0F);
        const wope::f32 dx = ep.x - pc.x;
        const wope::f32 dy = ep.y - pc.y;
        const wope::f32 d2 = dx * dx + dy * dy;
        if (d2 < best_dist_sq && d2 > 0.01F) {
            best_dist_sq = d2;
            const wope::f32 inv = 1.0F / std::sqrt(d2);
            dir = {dx * inv, dy * inv};
        }
    }

    const wope::f32 speed = evolved ? 265.0F : 215.0F;
    const wope::f32 dmg =
        (evolved ? 34.0F : (15.0F + 5.0F * static_cast<wope::f32>(level - 1U))) * stats.might_mult;
    const wope::i32 pierce = evolved ? 3 : (level >= 3U ? 2 : 1);

    const auto proj = reg_.create();
    reg_.emplace<wope::components::TransformComponent>(
        proj, wope::components::TransformComponent{.position = {pc.x - 8.0F, pc.y - 8.0F, 0.0F}});
    reg_.emplace<wope::components::SpriteComponent>(
        proj, wope::components::SpriteComponent{
                  .texture = textures_.props,
                  .source_rect = prop_source_rect(evolved ? prop_index::kHolyBolt
                                                          : prop_index::kMagicBolt),
                  .size = {16.0F, 16.0F},
                  .sort_layer = 24,
                  .visible = true,
              });
    reg_.emplace<ProjectileComponent>(
        proj, ProjectileComponent{
                  .source_weapon = WeaponType::MagicWand,
                  .velocity = {dir.x * speed, dir.y * speed},
                  .damage = dmg,
                  .radius = evolved ? 5.5F : 4.5F,
                  .knockback = 85.0F,
                  .lifetime = 1.5F,
                  .pierce_left = pierce,
                  .evolved = evolved,
              });
    emit_sfx(SfxKind::MagicCast, evolved ? 1.18F : 1.0F);
}

void CrimsonSimulation::fire_knife_bolt(const ComputedPlayerStats& stats, wope::u8 level,
                                        wope::u32 shot_index) {
    const auto& p = player();
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    const bool evolved = level >= kEvolvedWeaponLevel;

    const wope::Vec2 dir = normalize_or_default(p.facing, {1.0F, 0.0F});
    const wope::Vec2 perp{-dir.y, dir.x};
    const wope::f32 lateral =
        (static_cast<wope::f32>(shot_index % 3U) - 1.0F) * (evolved ? 4.5F : 3.5F);
    const wope::Vec2 spawn_pos{pc.x + perp.x * lateral, pc.y + perp.y * lateral};

    const wope::f32 speed = evolved ? 320.0F : 275.0F;
    const wope::f32 dmg =
        (evolved ? 26.0F : (12.0F + 4.0F * static_cast<wope::f32>(level - 1U))) * stats.might_mult;
    const wope::i32 pierce = evolved ? 3 : (level >= 4U ? 2 : 1);

    const auto proj = reg_.create();
    reg_.emplace<wope::components::TransformComponent>(
        proj, wope::components::TransformComponent{
                  .position = {spawn_pos.x - 8.0F, spawn_pos.y - 8.0F, 0.0F}});
    reg_.emplace<wope::components::SpriteComponent>(
        proj, wope::components::SpriteComponent{
                  .texture = textures_.props,
                  .source_rect = prop_source_rect(evolved ? prop_index::kThousandEdge
                                                          : prop_index::kSilverKnife),
                  .size = {16.0F, 16.0F},
                  .flip = dir.x < -0.1F ? wope::FlipMode::Horizontal : wope::FlipMode::None,
                  .sort_layer = 24,
                  .visible = true,
              });
    reg_.emplace<ProjectileComponent>(
        proj, ProjectileComponent{
                  .source_weapon = WeaponType::Knife,
                  .velocity = {dir.x * speed, dir.y * speed},
                  .damage = dmg,
                  .radius = 4.5F,
                  .knockback = 55.0F,
                  .lifetime = 1.15F,
                  .pierce_left = pierce,
                  .evolved = evolved,
              });
    emit_sfx(SfxKind::KnifeThrow, evolved ? 1.15F : 1.0F);
}

void CrimsonSimulation::pulse_garlic(const ComputedPlayerStats& stats, wope::u8 level) {
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    const bool evolved = level >= kEvolvedWeaponLevel;

    const wope::f32 radius =
        evolved ? 62.0F : (32.0F + 5.5F * static_cast<wope::f32>(level - 1U));
    const wope::f32 soul_bonus =
        evolved ? std::min(18.0F, static_cast<wope::f32>(state().kill_count) * 0.04F) : 0.0F;
    const wope::f32 dmg =
        ((evolved ? 22.0F + soul_bonus : (7.5F + 3.5F * static_cast<wope::f32>(level - 1U)))) *
        stats.might_mult;

    pulse_rings_.push_back(PulseRingFx{
        .center = pc,
        .radius = radius,
        .color = evolved ? wope::Color{202U, 78U, 212U, 255U}
                         : wope::Color{154U, 224U, 134U, 255U},
        .life = 0.22F,
        .max_life = 0.22F,
    });

    bool hit_any = false;
    std::vector<entt::entity> enemies{};
    for (auto e : reg_.view<EnemyComponent>()) {
        enemies.push_back(e);
    }
    for (auto e : enemies) {
        if (!reg_.valid(e)) {
            continue;
        }
        const auto& ec = reg_.get<EnemyComponent>(e);
        const auto& etf = reg_.get<wope::components::TransformComponent>(e);
        const wope::Vec2 ep = entity_center(etf, ec.is_boss ? 16.0F : 8.0F);
        const wope::f32 dx = ep.x - pc.x;
        const wope::f32 dy = ep.y - pc.y;
        const wope::f32 reach = radius + ec.radius;
        if (dx * dx + dy * dy <= reach * reach) {
            const wope::Vec2 dir = normalize_or_default({dx, dy});
            const wope::f32 kb = evolved ? 115.0F : 82.0F;
            damage_enemy(e, dmg, WeaponType::Garlic, {dir.x * kb, dir.y * kb}, false);
            hit_any = true;
        }
    }

    std::vector<entt::entity> props{};
    for (auto t : reg_.view<DestructiblePropComponent>()) {
        const auto& dp = reg_.get<DestructiblePropComponent>(t);
        if (dp.state == DestructibleState::Intact || dp.state == DestructibleState::Damaged) {
            props.push_back(t);
        }
    }
    for (auto t : props) {
        if (!reg_.valid(t)) {
            continue;
        }
        const auto& dp = reg_.get<DestructiblePropComponent>(t);
        if (dp.state != DestructibleState::Intact && dp.state != DestructibleState::Damaged) {
            continue;
        }
        const auto& ttf = reg_.get<wope::components::TransformComponent>(t);
        const wope::Vec2 tc = entity_center(ttf);
        const wope::f32 dx = tc.x - pc.x;
        const wope::f32 dy = tc.y - pc.y;
        const wope::f32 reach = radius + dp.radius;
        if (dx * dx + dy * dy <= reach * reach) {
            damage_destructible(t, dmg);
        }
    }

    if (hit_any) {
        emit_sfx(SfxKind::GarlicPulse, evolved ? 0.85F : 1.0F);
        if (evolved) {
            auto& inv = inventory();
            ++inv.soul_eater_ticks;
            if ((inv.soul_eater_ticks % 4U) == 0U) {
                heal_player(1.0F);
            }
        }
    }
}

void CrimsonSimulation::update_orbitals(const ComputedPlayerStats& stats, wope::u8 level,
                                        wope::f32 dt) {
    auto& inv = inventory();
    const wope::usize idx = static_cast<wope::usize>(WeaponType::OrbitalBible);
    const bool evolved = level >= kEvolvedWeaponLevel;

    if (evolved) {
        inv.orbital_active_timer = 1.0F;
    } else if (inv.orbital_active_timer > 0.0F) {
        inv.orbital_active_timer -= dt;
        if (inv.orbital_active_timer <= 0.0F) {
            const wope::f32 rest_cd =
                std::max(0.85F, 2.4F - 0.30F * static_cast<wope::f32>(level - 1U));
            inv.weapon_cooldowns[idx] = rest_cd * stats.cooldown_mult;
            return;
        }
    } else {
        inv.weapon_cooldowns[idx] -= dt;
        if (inv.weapon_cooldowns[idx] <= 0.0F) {
            inv.orbital_active_timer = 3.2F + 0.45F * static_cast<wope::f32>(level - 1U);
        } else {
            return;
        }
    }

    const wope::f32 angular_speed =
        evolved ? 5.6F : (3.2F + 0.45F * static_cast<wope::f32>(level - 1U));
    inv.orbital_angle += angular_speed * dt;
    if (inv.orbital_angle > wope::kTwoPi) {
        inv.orbital_angle -= wope::kTwoPi;
    }

    const auto orbs = active_orbitals();
    if (orbs.empty()) {
        return;
    }

    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    const wope::f32 dmg =
        (evolved ? 34.0F : (14.0F + 5.0F * static_cast<wope::f32>(level - 1U))) * stats.might_mult;

    scratch_enemies_.clear();
    for (auto e : reg_.view<EnemyComponent>()) {
        scratch_enemies_.push_back(e);
    }
    for (auto e : scratch_enemies_) {
        if (!reg_.valid(e)) {
            continue;
        }
        auto& ec = reg_.get<EnemyComponent>(e);
        if (ec.orbital_hit_cd > 0.0F) {
            continue;
        }
        const auto& etf = reg_.get<wope::components::TransformComponent>(e);
        const wope::Vec2 ep = entity_center(etf, ec.is_boss ? 16.0F : 8.0F);
        for (const auto& orb : orbs) {
            const wope::f32 dx = ep.x - orb.pos.x;
            const wope::f32 dy = ep.y - orb.pos.y;
            const wope::f32 reach = 8.0F + ec.radius;
            if (dx * dx + dy * dy <= reach * reach) {
                ec.orbital_hit_cd = evolved ? 0.24F : 0.32F;
                const wope::Vec2 push = normalize_or_default({ep.x - pc.x, ep.y - pc.y});
                damage_enemy(e, dmg, WeaponType::OrbitalBible, {push.x * 105.0F, push.y * 105.0F},
                             false);
                break;
            }
        }
    }

    scratch_props_.clear();
    for (auto t : reg_.view<DestructiblePropComponent>()) {
        const auto& dp = reg_.get<DestructiblePropComponent>(t);
        if (dp.state == DestructibleState::Intact || dp.state == DestructibleState::Damaged) {
            scratch_props_.push_back(t);
        }
    }
    for (auto t : scratch_props_) {
        if (!reg_.valid(t)) {
            continue;
        }
        auto& dp = reg_.get<DestructiblePropComponent>(t);
        if ((dp.state != DestructibleState::Intact && dp.state != DestructibleState::Damaged) ||
            dp.orbital_hit_cd > 0.0F) {
            continue;
        }
        const auto& ttf = reg_.get<wope::components::TransformComponent>(t);
        const wope::Vec2 tc = entity_center(ttf);
        const wope::f32 reach = 8.0F + dp.radius;
        for (const auto& orb : orbs) {
            const wope::f32 dx = tc.x - orb.pos.x;
            const wope::f32 dy = tc.y - orb.pos.y;
            if (dx * dx + dy * dy <= reach * reach) {
                dp.orbital_hit_cd = evolved ? 0.24F : 0.32F;
                damage_destructible(t, dmg);
                break;
            }
        }
    }
}

void CrimsonSimulation::fire_lightning(const ComputedPlayerStats& stats, wope::u8 level) {
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    const bool evolved = level >= kEvolvedWeaponLevel;

    // Gather candidate enemies within visible neighborhood.
    std::vector<entt::entity> candidates{};
    auto view = reg_.view<EnemyComponent, wope::components::TransformComponent>();
    for (auto e : view) {
        const auto& ec = view.get<EnemyComponent>(e);
        const auto& etf = view.get<wope::components::TransformComponent>(e);
        const wope::Vec2 ep = entity_center(etf, ec.is_boss ? 16.0F : 8.0F);
        const wope::f32 dx = ep.x - pc.x;
        const wope::f32 dy = ep.y - pc.y;
        if (dx * dx + dy * dy <= 195.0F * 195.0F) {
            candidates.push_back(e);
        }
    }
    if (candidates.empty()) {
        return;
    }

    const wope::u32 strike_count =
        (evolved ? 5U : static_cast<wope::u32>(level)) + stats.bonus_amount;
    const wope::f32 blast_r =
        evolved ? 34.0F : (22.0F + 3.0F * static_cast<wope::f32>(level - 1U));
    const wope::f32 dmg =
        (evolved ? 72.0F : (28.0F + 10.0F * static_cast<wope::f32>(level - 1U))) * stats.might_mult;

    emit_sfx(SfxKind::LightningStrike, evolved ? 0.90F : 1.0F);
    wope::components::trigger_camera_shake(reg_, 0.12F, evolved ? 2.2F : 1.2F);

    std::vector<entt::entity> all_enemies{};
    for (auto e : reg_.view<EnemyComponent>()) {
        all_enemies.push_back(e);
    }
    std::vector<entt::entity> all_props{};
    for (auto t : reg_.view<DestructiblePropComponent>()) {
        const auto& dp = reg_.get<DestructiblePropComponent>(t);
        if (dp.state == DestructibleState::Intact || dp.state == DestructibleState::Damaged) {
            all_props.push_back(t);
        }
    }

    for (wope::u32 s = 0U; s < strike_count; ++s) {
        if (candidates.empty()) {
            break;
        }
        const wope::u32 pick = rng_.next_range(static_cast<wope::u32>(candidates.size()));
        const entt::entity target = candidates[pick];
        if (!reg_.valid(target)) {
            continue;
        }
        const auto& tec = reg_.get<EnemyComponent>(target);
        const auto& ttf = reg_.get<wope::components::TransformComponent>(target);
        const wope::Vec2 strike_pos = entity_center(ttf, tec.is_boss ? 16.0F : 8.0F);

        lightning_fx_.push_back(LightningBoltFx{
            .target = strike_pos,
            .radius = blast_r,
            .life = 0.24F,
            .max_life = 0.24F,
            .evolved = evolved,
        });
        if (evolved) {
            pulse_rings_.push_back(PulseRingFx{
                .center = strike_pos,
                .radius = blast_r,
                .color = wope::Color{170U, 236U, 255U, 255U},
                .life = 0.24F,
                .max_life = 0.24F,
            });
        }
        emit_burst_particles(strike_pos, wope::Color{164U, 234U, 255U, 255U}, 8U, 35.0F, 95.0F,
                             0.25F);
        emit_impact_flash(strike_pos, evolved ? wope::Color{252U, 224U, 102U, 255U}
                                              : wope::Color{170U, 236U, 255U, 255U},
                          evolved ? 12.0F : 9.0F);

        for (auto e : all_enemies) {
            if (!reg_.valid(e)) {
                continue;
            }
            const auto& ec = reg_.get<EnemyComponent>(e);
            const auto& etf = reg_.get<wope::components::TransformComponent>(e);
            const wope::Vec2 ep = entity_center(etf, ec.is_boss ? 16.0F : 8.0F);
            const wope::f32 dx = ep.x - strike_pos.x;
            const wope::f32 dy = ep.y - strike_pos.y;
            const wope::f32 reach = blast_r + ec.radius;
            if (dx * dx + dy * dy <= reach * reach) {
                const bool is_direct = (e == target);
                const wope::Vec2 push = normalize_or_default({dx, dy});
                damage_enemy(e, is_direct ? dmg : dmg * 0.72F, WeaponType::Lightning,
                             {push.x * 70.0F, push.y * 70.0F}, is_direct && evolved);
            }
        }

        for (auto t : all_props) {
            if (!reg_.valid(t)) {
                continue;
            }
            const auto& dp = reg_.get<DestructiblePropComponent>(t);
            if (dp.state != DestructibleState::Intact && dp.state != DestructibleState::Damaged) {
                continue;
            }
            const auto& dtf = reg_.get<wope::components::TransformComponent>(t);
            const wope::Vec2 tp = entity_center(dtf);
            const wope::f32 dx = tp.x - strike_pos.x;
            const wope::f32 dy = tp.y - strike_pos.y;
            const wope::f32 reach = blast_r + dp.radius;
            if (dx * dx + dy * dy <= reach * reach) {
                damage_destructible(t, dmg);
            }
        }
    }
}

void CrimsonSimulation::update_projectiles(wope::f32 dt) {
    const auto& tm = reg_.get<wope::components::TilemapComponent>(tilemap_entity_);

    // 1. Player projectiles
    scratch_doomed_.clear();
    scratch_projectiles_.clear();
    for (auto e : reg_.view<ProjectileComponent>()) {
        scratch_projectiles_.push_back(e);
    }
    scratch_enemies_.clear();
    for (auto e : reg_.view<EnemyComponent>()) {
        scratch_enemies_.push_back(e);
    }
    scratch_props_.clear();
    for (auto t : reg_.view<DestructiblePropComponent>()) {
        const auto& dp = reg_.get<DestructiblePropComponent>(t);
        if (dp.state == DestructibleState::Intact || dp.state == DestructibleState::Damaged) {
            scratch_props_.push_back(t);
        }
    }

    for (auto p_ent : scratch_projectiles_) {
        if (!reg_.valid(p_ent)) {
            continue;
        }
        auto& proj = reg_.get<ProjectileComponent>(p_ent);
        auto& tf = reg_.get<wope::components::TransformComponent>(p_ent);
        proj.lifetime -= dt;
        tf.position.x += proj.velocity.x * dt;
        tf.position.y += proj.velocity.y * dt;

        const wope::Vec2 pos = entity_center(tf);
        const wope::i32 tx = static_cast<wope::i32>(pos.x / static_cast<wope::f32>(kTileSize));
        const wope::i32 ty = static_cast<wope::i32>(pos.y / static_cast<wope::f32>(kTileSize));
        const bool hit_wall = tm.is_tile_solid(tx, ty);
        if (proj.lifetime <= 0.0F || hit_wall) {
            if (hit_wall) {
                emit_impact_flash(pos, proj.evolved ? wope::Color{252U, 214U, 82U, 255U}
                                                    : wope::Color{174U, 214U, 246U, 255U},
                                  5.0F);
                emit_burst_particles(pos, wope::Color{188U, 198U, 220U, 255U}, 3U, 18.0F, 52.0F,
                                     0.18F);
            }
            scratch_doomed_.push_back(p_ent);
            continue;
        }

        // Check enemy collisions.
        bool destroyed = false;
        for (auto e : scratch_enemies_) {
            if (!reg_.valid(e) || e == proj.last_hit) {
                continue;
            }
            const auto& ec = reg_.get<EnemyComponent>(e);
            const auto& etf = reg_.get<wope::components::TransformComponent>(e);
            const wope::Vec2 ep = entity_center(etf, ec.is_boss ? 16.0F : 8.0F);
            const wope::f32 dx = ep.x - pos.x;
            const wope::f32 dy = ep.y - pos.y;
            const wope::f32 reach = proj.radius + ec.radius;
            if (dx * dx + dy * dy <= reach * reach) {
                const wope::Vec2 kb_dir = normalize_or_default(proj.velocity);
                damage_enemy(e, proj.damage, proj.source_weapon,
                             {kb_dir.x * proj.knockback, kb_dir.y * proj.knockback},
                             proj.evolved && (rng_.next_unit_f32() < 0.22F));
                proj.last_hit = e;
                --proj.pierce_left;
                if (proj.pierce_left <= 0) {
                    scratch_doomed_.push_back(p_ent);
                    destroyed = true;
                    break;
                }
            }
        }
        if (destroyed) {
            continue;
        }

        // Check destructible prop collisions (single-hit per prop via last_hit, matching enemies).
        for (auto t : scratch_props_) {
            if (!reg_.valid(t) || t == proj.last_hit) {
                continue;
            }
            const auto& dp = reg_.get<DestructiblePropComponent>(t);
            if (dp.state != DestructibleState::Intact && dp.state != DestructibleState::Damaged) {
                continue;
            }
            const auto& ttf = reg_.get<wope::components::TransformComponent>(t);
            const wope::Vec2 tc = entity_center(ttf);
            const wope::f32 dx = tc.x - pos.x;
            const wope::f32 dy = tc.y - pos.y;
            const wope::f32 reach = proj.radius + dp.radius;
            if (dx * dx + dy * dy <= reach * reach) {
                proj.last_hit = t;
                damage_destructible(t, proj.damage);
                --proj.pierce_left;
                if (proj.pierce_left <= 0) {
                    scratch_doomed_.push_back(p_ent);
                    break;
                }
            }
        }
    }

    for (auto e : scratch_doomed_) {
        if (reg_.valid(e)) {
            reg_.destroy(e);
        }
    }

    // 2. Enemy projectiles (Cultist & Boss orbs)
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    scratch_doomed_.clear();
    auto ep_view = reg_.view<EnemyProjectileComponent, wope::components::TransformComponent>();
    for (auto e : ep_view) {
        auto& ep = ep_view.get<EnemyProjectileComponent>(e);
        auto& tf = ep_view.get<wope::components::TransformComponent>(e);
        ep.lifetime -= dt;
        tf.position.x += ep.velocity.x * dt;
        tf.position.y += ep.velocity.y * dt;

        const wope::Vec2 pos = entity_center(tf);
        const wope::i32 tx = static_cast<wope::i32>(pos.x / static_cast<wope::f32>(kTileSize));
        const wope::i32 ty = static_cast<wope::i32>(pos.y / static_cast<wope::f32>(kTileSize));
        if (ep.lifetime <= 0.0F || (!ep.from_boss && tm.is_tile_solid(tx, ty)) ||
            pos.x < 16.0F || pos.y < 16.0F || pos.x > kArenaWidthF - 16.0F ||
            pos.y > kArenaHeightF - 16.0F) {
            scratch_doomed_.push_back(e);
            continue;
        }

        const wope::f32 dx = pos.x - pc.x;
        const wope::f32 dy = pos.y - pc.y;
        const wope::f32 reach = ep.radius + kPlayerRadius;
        if (dx * dx + dy * dy <= reach * reach) {
            damage_player(ep.damage);
            scratch_doomed_.push_back(e);
        }
    }
    for (auto e : scratch_doomed_) {
        if (reg_.valid(e)) {
            reg_.destroy(e);
        }
    }
}

void CrimsonSimulation::spawn_enemy_orb(wope::Vec2 origin, wope::Vec2 velocity, wope::f32 damage,
                                        bool from_boss) {
    const auto e = reg_.create();
    reg_.emplace<wope::components::TransformComponent>(
        e, wope::components::TransformComponent{
               .position = {origin.x - 8.0F, origin.y - 8.0F, 0.0F}});
    reg_.emplace<wope::components::SpriteComponent>(
        e, wope::components::SpriteComponent{
               .texture = textures_.props,
               .source_rect =
                   prop_source_rect(from_boss ? prop_index::kBossOrb : prop_index::kEnemyOrb),
               .size = {16.0F, 16.0F},
               .sort_layer = 25,
               .visible = true,
           });
    reg_.emplace<EnemyProjectileComponent>(
        e, EnemyProjectileComponent{
               .velocity = velocity,
               .damage = damage,
               .radius = from_boss ? 4.8F : 3.6F,
               .lifetime = from_boss ? 4.2F : 3.2F,
               .from_boss = from_boss,
           });
}

void CrimsonSimulation::update_enemies(wope::f32 dt) {
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    const auto& tm = reg_.get<wope::components::TilemapComponent>(tilemap_entity_);

    std::vector<entt::entity> enemies{};
    for (auto e : reg_.view<EnemyComponent>()) {
        enemies.push_back(e);
    }
    std::vector<wope::Vec2> pending_necro_summons{};

    // 1. Advance AI, knockback, and tile collision for every enemy.
    for (auto e : enemies) {
        if (!reg_.valid(e)) {
            continue;
        }
        auto& ec = reg_.get<EnemyComponent>(e);
        auto& tf = reg_.get<wope::components::TransformComponent>(e);
        auto& sprite = reg_.get<wope::components::SpriteComponent>(e);
        const wope::f32 half_s = ec.is_boss ? 16.0F : 8.0F;
        wope::Vec2 pos = entity_center(tf, half_s);

        if (ec.hit_flash_timer > 0.0F) {
            ec.hit_flash_timer = std::max(0.0F, ec.hit_flash_timer - dt);
        }
        if (ec.orbital_hit_cd > 0.0F) {
            ec.orbital_hit_cd = std::max(0.0F, ec.orbital_hit_cd - dt);
        }

        // Decay knockback velocity.
        pos.x += ec.knockback_vel.x * dt;
        pos.y += ec.knockback_vel.y * dt;
        const wope::f32 damp = std::max(0.0F, 1.0F - 9.0F * dt);
        ec.knockback_vel.x *= damp;
        ec.knockback_vel.y *= damp;

        // Specialized Final Boss AI.
        if (ec.kind == EnemyKind::FinalBoss && reg_.all_of<BossComponent>(e)) {
            auto& boss = reg_.get<BossComponent>(e);
            tf.position.x = pos.x - half_s;
            tf.position.y = pos.y - half_s;
            update_final_boss(e, ec, boss, pc, dt);
            // Re-read position updated by boss AI.
            pos = entity_center(tf, half_s);
        } else {
            const wope::Vec2 to_player{pc.x - pos.x, pc.y - pos.y};
            const wope::f32 dist = std::sqrt(to_player.x * to_player.x + to_player.y * to_player.y);
            const wope::Vec2 dir = dist > 0.01F ? wope::Vec2{to_player.x / dist, to_player.y / dist}
                                                : wope::Vec2{1.0F, 0.0F};
            const wope::Vec2 perp{-dir.y, dir.x};

            if (ec.kind == EnemyKind::Cultist) {
                // Cultist keeps medium range and fires crimson bolts.
                if (dist > 102.0F) {
                    pos.x += dir.x * ec.move_speed * dt;
                    pos.y += dir.y * ec.move_speed * dt;
                } else if (dist < 62.0F) {
                    pos.x -= dir.x * (ec.move_speed * 0.6F) * dt;
                    pos.y -= dir.y * (ec.move_speed * 0.6F) * dt;
                }
                ec.ai_timer -= dt;
                if (ec.ai_timer <= 0.0F && dist < 175.0F) {
                    ec.ai_timer = 2.35F;
                    spawn_enemy_orb(pos, {dir.x * 104.0F, dir.y * 104.0F}, 11.0F, false);
                }
            } else if (ec.kind == EnemyKind::Knight) {
                // Armored Knight charges periodically in straight bursts.
                if (ec.action_timer > 0.0F) {
                    ec.action_timer -= dt;
                    pos.x += ec.charge_dir.x * (ec.move_speed * 2.55F) * dt;
                    pos.y += ec.charge_dir.y * (ec.move_speed * 2.55F) * dt;
                } else {
                    pos.x += dir.x * ec.move_speed * dt;
                    pos.y += dir.y * ec.move_speed * dt;
                    ec.ai_timer -= dt;
                    if (ec.ai_timer <= 0.0F && dist < 120.0F) {
                        ec.ai_timer = 3.2F;
                        ec.action_timer = 0.55F;
                        ec.charge_dir = dir;
                    }
                }
            } else if (ec.kind == EnemyKind::Werewolf) {
                // Feral Werewolf weaves while flanking, then lunges straight in close quarters.
                ec.ai_phase += dt * 4.6F;
                if (dist > 58.0F) {
                    const wope::f32 weave = std::sin(ec.ai_phase) * 0.55F;
                    const wope::Vec2 move_dir = normalize_or_default(
                        {dir.x + perp.x * weave, dir.y + perp.y * weave}, dir);
                    pos.x += move_dir.x * ec.move_speed * dt;
                    pos.y += move_dir.y * ec.move_speed * dt;
                } else {
                    pos.x += dir.x * (ec.move_speed * 1.22F) * dt;
                    pos.y += dir.y * (ec.move_speed * 1.22F) * dt;
                }
            } else if (ec.kind == EnemyKind::Gargoyle) {
                // Stone Gargoyle glides over obstacles and periodically dive-swoops.
                if (ec.action_timer > 0.0F) {
                    ec.action_timer -= dt;
                    pos.x += ec.charge_dir.x * (ec.move_speed * 2.15F) * dt;
                    pos.y += ec.charge_dir.y * (ec.move_speed * 2.15F) * dt;
                } else {
                    pos.x += dir.x * ec.move_speed * dt;
                    pos.y += dir.y * ec.move_speed * dt;
                    ec.ai_timer -= dt;
                    if (ec.ai_timer <= 0.0F && dist < 140.0F) {
                        ec.ai_timer = 3.4F;
                        ec.action_timer = 0.62F;
                        ec.charge_dir = dir;
                    }
                }
            } else if (ec.kind == EnemyKind::Necromancer) {
                // Necromancer kites at backline distance and summons Skeleton pairs.
                if (dist > 142.0F) {
                    pos.x += dir.x * ec.move_speed * dt;
                    pos.y += dir.y * ec.move_speed * dt;
                } else if (dist < 84.0F) {
                    pos.x -= dir.x * (ec.move_speed * 0.72F) * dt;
                    pos.y -= dir.y * (ec.move_speed * 0.72F) * dt;
                }
                ec.ai_timer -= dt;
                if (ec.ai_timer <= 0.0F && dist < 215.0F) {
                    ec.ai_timer = 4.8F;
                    pulse_rings_.push_back(PulseRingFx{
                        .center = pos,
                        .radius = 22.0F,
                        .color = wope::Color{110U, 214U, 255U, 255U},
                        .life = 0.28F,
                        .max_life = 0.28F,
                    });
                    emit_burst_particles(pos, wope::Color{136U, 224U, 255U, 255U}, 8U, 25.0F, 65.0F,
                                         0.32F);
                    pending_necro_summons.push_back({pos.x + perp.x * 16.0F, pos.y + perp.y * 16.0F});
                    pending_necro_summons.push_back({pos.x - perp.x * 16.0F, pos.y - perp.y * 16.0F});
                }
            } else if (ec.kind == EnemyKind::VampireSpawn) {
                // Vampire Spawn stalks swiftly and shadow-blinks to flank the player with a blood bolt.
                pos.x += dir.x * ec.move_speed * dt;
                pos.y += dir.y * ec.move_speed * dt;
                ec.ai_timer -= dt;
                if (ec.ai_timer <= 0.0F && dist > 45.0F && dist < 155.0F) {
                    ec.ai_timer = 3.4F;
                    const wope::f32 side = ec.ai_phase >= 0.0F ? 1.0F : -1.0F;
                    ec.ai_phase = -side;
                    wope::Vec2 blink_target{
                        pc.x + perp.x * side * 52.0F - dir.x * 14.0F,
                        pc.y + perp.y * side * 52.0F - dir.y * 14.0F,
                    };
                    blink_target = wope::spatial::resolve_circle_tilemap(tm, blink_target, ec.radius);
                    const wope::f32 bdx = pc.x - blink_target.x;
                    const wope::f32 bdy = pc.y - blink_target.y;
                    if (bdx * bdx + bdy * bdy >= 34.0F * 34.0F) {
                        emit_burst_particles(pos, wope::Color{198U, 36U, 64U, 255U}, 8U, 20.0F,
                                             60.0F, 0.28F);
                        pos = blink_target;
                        emit_burst_particles(pos, wope::Color{240U, 64U, 96U, 255U}, 8U, 25.0F,
                                             70.0F, 0.28F);
                        const wope::Vec2 aim = normalize_or_default({pc.x - pos.x, pc.y - pos.y});
                        spawn_enemy_orb(pos, {aim.x * 124.0F, aim.y * 124.0F}, 12.0F, false);
                    }
                }
            } else if (ec.kind == EnemyKind::InfernalSkull) {
                // Infernal Skull spirals around the player over obstacles and spits fire embers.
                const wope::f32 spin_sign = ec.ai_phase >= 0.0F ? 1.0F : -1.0F;
                const wope::f32 radial_w = dist > 44.0F ? 0.62F : 0.20F;
                const wope::f32 tangent_w = dist > 44.0F ? 0.78F : 0.98F;
                const wope::Vec2 spiral_dir = normalize_or_default(
                    {dir.x * radial_w + perp.x * spin_sign * tangent_w,
                     dir.y * radial_w + perp.y * spin_sign * tangent_w},
                    dir);
                pos.x += spiral_dir.x * ec.move_speed * dt;
                pos.y += spiral_dir.y * ec.move_speed * dt;
                ec.ai_timer -= dt;
                if (ec.ai_timer <= 0.0F && dist < 118.0F) {
                    ec.ai_timer = 2.6F;
                    spawn_enemy_orb(pos, {dir.x * 116.0F, dir.y * 116.0F}, 10.0F, false);
                }
            } else if (ec.kind == EnemyKind::MiniBoss) {
                // Blood Warden stalks and fires 6-orb radial spreads.
                pos.x += dir.x * ec.move_speed * dt;
                pos.y += dir.y * ec.move_speed * dt;
                ec.ai_timer -= dt;
                if (ec.ai_timer <= 0.0F && dist < 190.0F) {
                    ec.ai_timer = 2.2F;
                    pulse_rings_.push_back(PulseRingFx{
                        .center = pos,
                        .radius = 30.0F,
                        .color = wope::Color{246U, 90U, 96U, 255U},
                        .life = 0.24F,
                        .max_life = 0.24F,
                    });
                    radial_bursts_.push_back(RadialBurstFx{
                        .center = pos,
                        .inner_r = 8.0F,
                        .outer_r = 24.0F,
                        .ray_count = 6U,
                        .phase = std::atan2(dir.y, dir.x),
                        .color = wope::Color{252U, 198U, 74U, 255U},
                        .life = 0.16F,
                        .max_life = 0.16F,
                    });
                    const wope::f32 base_ang = std::atan2(dir.y, dir.x);
                    for (wope::i32 k = 0; k < 6; ++k) {
                        const wope::f32 ang = base_ang + static_cast<wope::f32>(k) * (wope::kTwoPi / 6.0F);
                        spawn_enemy_orb(pos, {std::cos(ang) * 96.0F, std::sin(ang) * 96.0F}, 14.0F,
                                        true);
                    }
                }
            } else {
                // Bat, Skeleton, Zombie, Ghost, BloatFiend chase directly.
                pos.x += dir.x * ec.move_speed * dt;
                pos.y += dir.y * ec.move_speed * dt;
            }

            if (ec.passes_walls) {
                pos.x = std::clamp(pos.x, 20.0F, kArenaWidthF - 20.0F);
                pos.y = std::clamp(pos.y, 20.0F, kArenaHeightF - 20.0F);
            } else {
                pos = wope::spatial::resolve_circle_tilemap(tm, pos, ec.radius);
            }

            sprite.flip = (pc.x < pos.x) ? wope::FlipMode::Horizontal : wope::FlipMode::None;
            tf.position.x = pos.x - half_s;
            tf.position.y = pos.y - half_s;
        }

        // Contact damage against player.
        const wope::f32 dx = pc.x - pos.x;
        const wope::f32 dy = pc.y - pos.y;
        const wope::f32 hit_r = ec.radius + kPlayerRadius;
        if (dx * dx + dy * dy <= hit_r * hit_r) {
            damage_player(ec.contact_damage);
        }
    }

    // Spawn deferred Necromancer skeleton summons safely outside the enemy component loop.
    if (!pending_necro_summons.empty()) {
        wope::u32 active = active_enemy_count();
        for (const wope::Vec2& spos : pending_necro_summons) {
            if (active >= kMaxActiveEnemies) {
                break;
            }
            const auto summoned = spawn_enemy(EnemyKind::Skeleton, spos);
            enemies.push_back(summoned);
            ++active;
        }
    }

    // 2. Soft enemy-enemy separation accelerated by wope::spatial::UniformGrid2D broadphase.
    enemy_grid_.clear();
    const wope::usize n = enemies.size();
    for (wope::usize i = 0U; i < n; ++i) {
        const auto e = enemies[i];
        if (!reg_.valid(e)) {
            continue;
        }
        const auto& ec = reg_.get<EnemyComponent>(e);
        const auto& tf = reg_.get<wope::components::TransformComponent>(e);
        enemy_grid_.insert(static_cast<wope::u32>(i), entity_center(tf, ec.is_boss ? 16.0F : 8.0F));
    }

    for (wope::usize i = 0U; i < n; ++i) {
        const auto ea = enemies[i];
        if (!reg_.valid(ea)) {
            continue;
        }
        const auto& eca = reg_.get<EnemyComponent>(ea);
        auto& tfa = reg_.get<wope::components::TransformComponent>(ea);
        const wope::f32 ha = eca.is_boss ? 16.0F : 8.0F;
        wope::Vec2 pa = entity_center(tfa, ha);

        enemy_grid_.query_radius(pa, eca.radius + 16.0F, [&](wope::u32 j_u32) {
            const wope::usize j = static_cast<wope::usize>(j_u32);
            if (j <= i || j >= n) {
                return;
            }
            const auto eb = enemies[j];
            if (!reg_.valid(eb)) {
                return;
            }
            const auto& ecb = reg_.get<EnemyComponent>(eb);
            auto& tfb = reg_.get<wope::components::TransformComponent>(eb);
            const wope::f32 hb = ecb.is_boss ? 16.0F : 8.0F;
            wope::Vec2 pb = entity_center(tfb, hb);

            const wope::f32 dx = pb.x - pa.x;
            const wope::f32 dy = pb.y - pa.y;
            const wope::f32 min_d = (eca.radius + ecb.radius) * 0.85F;
            const wope::f32 d2 = dx * dx + dy * dy;
            if (d2 < min_d * min_d && d2 > 0.001F) {
                const wope::f32 d = std::sqrt(d2);
                const wope::f32 push = (min_d - d) * 0.32F;
                const wope::f32 nx = dx / d;
                const wope::f32 ny = dy / d;
                if (!eca.is_boss) {
                    pa.x -= nx * push;
                    pa.y -= ny * push;
                    if (eca.passes_walls) {
                        pa.x = std::clamp(pa.x, 20.0F, kArenaWidthF - 20.0F);
                        pa.y = std::clamp(pa.y, 20.0F, kArenaHeightF - 20.0F);
                    } else {
                        pa = wope::spatial::resolve_circle_tilemap(tm, pa, eca.radius);
                    }
                    tfa.position.x = pa.x - ha;
                    tfa.position.y = pa.y - ha;
                }
                if (!ecb.is_boss) {
                    pb.x += nx * push;
                    pb.y += ny * push;
                    if (ecb.passes_walls) {
                        pb.x = std::clamp(pb.x, 20.0F, kArenaWidthF - 20.0F);
                        pb.y = std::clamp(pb.y, 20.0F, kArenaHeightF - 20.0F);
                    } else {
                        pb = wope::spatial::resolve_circle_tilemap(tm, pb, ecb.radius);
                    }
                    tfb.position.x = pb.x - hb;
                    tfb.position.y = pb.y - hb;
                }
            }
        });
    }
}

void CrimsonSimulation::update_final_boss(entt::entity entity, EnemyComponent& enemy,
                                          BossComponent& boss, wope::Vec2 player_pos,
                                          wope::f32 dt) {
    auto& tf = reg_.get<wope::components::TransformComponent>(entity);
    auto& sprite = reg_.get<wope::components::SpriteComponent>(entity);
    const auto& tm = reg_.get<wope::components::TilemapComponent>(tilemap_entity_);
    wope::Vec2 pos = entity_center(tf, 16.0F);

    // Check phase transitions by HP ratio.
    const wope::f32 hp_ratio = enemy.hp / std::max(1.0F, enemy.max_hp);
    if (boss.phase == 1U && hp_ratio <= 0.65F) {
        boss.phase = 2U;
        boss.attack_state = 0U;
        boss.state_timer = 1.4F;
        enemy.move_speed = 54.0F;
        state().lightning_flash_timer = 0.45F;
        emit_sfx(SfxKind::BossPhaseShift);
        wope::components::trigger_camera_shake(reg_, 0.45F, 4.0F);
        trigger_banner("MALAKOR PHASE II: BLOOD FRENZY!", 3.0F,
                       wope::Color{255U, 90U, 104U, 255U});
        pulse_rings_.push_back(PulseRingFx{
            .center = pos,
            .radius = 84.0F,
            .color = wope::Color{240U, 48U, 72U, 255U},
            .life = 0.40F,
            .max_life = 0.40F,
        });
        radial_bursts_.push_back(RadialBurstFx{
            .center = pos,
            .inner_r = 10.0F,
            .outer_r = 46.0F,
            .ray_count = 14U,
            .phase = 0.15F,
            .color = wope::Color{255U, 108U, 96U, 255U},
            .life = 0.28F,
            .max_life = 0.28F,
        });
        emit_smoke_plume(pos, 6U, wope::Color{36U, 16U, 24U, 255U},
                         wope::Color{110U, 32U, 48U, 255U}, wope::Color{184U, 114U, 126U, 255U},
                         1.50F, 2.20F, 5.0F);
        trigger_speedlines(0.42F, 0.65F, wope::Color{248U, 74U, 92U, 255U});
    } else if (boss.phase == 2U && hp_ratio <= 0.30F) {
        boss.phase = 3U;
        boss.attack_state = 0U;
        boss.state_timer = 1.1F;
        enemy.move_speed = 62.0F;
        state().lightning_flash_timer = 0.55F;
        emit_sfx(SfxKind::BossPhaseShift, 1.15F);
        wope::components::trigger_camera_shake(reg_, 0.55F, 5.0F);
        trigger_banner("MALAKOR PHASE III: CRIMSON ECLIPSE!", 3.2F,
                       wope::Color{255U, 54U, 66U, 255U});
        pulse_rings_.push_back(PulseRingFx{
            .center = pos,
            .radius = 96.0F,
            .color = wope::Color{252U, 198U, 72U, 255U},
            .life = 0.46F,
            .max_life = 0.46F,
        });
        radial_bursts_.push_back(RadialBurstFx{
            .center = pos,
            .inner_r = 12.0F,
            .outer_r = 56.0F,
            .ray_count = 16U,
            .phase = 0.0F,
            .color = wope::Color{252U, 212U, 88U, 255U},
            .life = 0.32F,
            .max_life = 0.32F,
        });
        emit_smoke_plume(pos, 8U, wope::Color{32U, 14U, 22U, 255U},
                         wope::Color{128U, 34U, 52U, 255U}, wope::Color{214U, 146U, 110U, 255U},
                         1.65F, 2.40F, 5.5F);
        trigger_speedlines(0.55F, 0.80F, wope::Color{252U, 198U, 72U, 255U});
        // Unleash an immediate 12-orb Blood Nova!
        for (wope::i32 k = 0; k < 12; ++k) {
            const wope::f32 ang = static_cast<wope::f32>(k) * (wope::kTwoPi / 12.0F);
            spawn_enemy_orb(pos, {std::cos(ang) * 112.0F, std::sin(ang) * 112.0F}, 18.0F, true);
        }
    }

    const wope::Vec2 to_player{player_pos.x - pos.x, player_pos.y - pos.y};
    const wope::Vec2 dir = normalize_or_default(to_player);

    // Periodic escort summon.
    boss.summon_timer -= dt;
    if (boss.summon_timer <= 0.0F && active_enemy_count() < 26U) {
        boss.summon_timer = (boss.phase == 3U) ? 7.5F : 9.5F;
        const wope::u32 count = (boss.phase >= 2U) ? 4U : 3U;
        for (wope::u32 i = 0U; i < count; ++i) {
            const wope::f32 ang = static_cast<wope::f32>(i) * (wope::kTwoPi / static_cast<wope::f32>(count));
            const wope::Vec2 spos{
                std::clamp(pos.x + std::cos(ang) * 34.0F, 32.0F, kArenaWidthF - 32.0F),
                std::clamp(pos.y + std::sin(ang) * 34.0F, 32.0F, kArenaHeightF - 32.0F),
            };
            EnemyKind escort = EnemyKind::Bat;
            if (boss.phase == 3U) {
                escort = (i % 2U == 0U) ? EnemyKind::VampireSpawn : EnemyKind::InfernalSkull;
            } else if (boss.phase == 2U) {
                escort = (i % 2U == 0U) ? EnemyKind::Werewolf : EnemyKind::InfernalSkull;
            } else {
                escort = (i % 2U == 0U) ? EnemyKind::Werewolf : EnemyKind::Bat;
            }
            (void)spawn_enemy(escort, spos);
        }
    }

    // Attack state machine: 0=stalk, 1=telegraph_dash, 2=dashing, 3=spiral_cast.
    boss.state_timer -= dt;
    if (boss.attack_state == 0U) {
        // Stalk player and fire aimed fan spreads.
        pos.x += dir.x * enemy.move_speed * dt;
        pos.y += dir.y * enemy.move_speed * dt;

        boss.shoot_timer -= dt;
        if (boss.shoot_timer <= 0.0F) {
            boss.shoot_timer = (boss.phase == 1U) ? 1.65F : (boss.phase == 2U ? 1.35F : 1.10F);
            const wope::i32 fan_half = (boss.phase >= 2U) ? 3 : 2;
            const wope::f32 base_ang = std::atan2(dir.y, dir.x);
            for (wope::i32 k = -fan_half; k <= fan_half; ++k) {
                const wope::f32 ang = base_ang + static_cast<wope::f32>(k) * 0.22F;
                spawn_enemy_orb(pos, {std::cos(ang) * 116.0F, std::sin(ang) * 116.0F}, 16.0F, true);
            }
        }

        if (boss.state_timer <= 0.0F) {
            if (boss.phase >= 2U) {
                // Enter telegraphed Crimson Dash with warning shockwave!
                boss.attack_state = 1U;
                boss.state_timer = (boss.phase == 3U) ? 0.55F : 0.68F;
                boss.dash_target = {
                    std::clamp(pos.x + dir.x * 135.0F, 36.0F, kArenaWidthF - 36.0F),
                    std::clamp(pos.y + dir.y * 135.0F, 36.0F, kArenaHeightF - 36.0F),
                };
                boss.dash_vel = {dir.x * 230.0F, dir.y * 230.0F};
                dash_telegraphs_.push_back(BossDashTelegraphFx{
                    .start = pos,
                    .end = boss.dash_target,
                    .life = boss.state_timer,
                    .max_life = boss.state_timer,
                });
                pulse_rings_.push_back(PulseRingFx{
                    .center = pos,
                    .radius = 44.0F,
                    .color = wope::Color{252U, 206U, 72U, 255U},
                    .life = 0.34F,
                    .max_life = 0.34F,
                });
            } else {
                // Phase 1 transitions into a short radial spiral cast.
                boss.attack_state = 3U;
                boss.state_timer = 1.6F;
                boss.shoot_timer = 0.05F;
            }
        }
    } else if (boss.attack_state == 1U) {
        // Telegraph pause: crackling embers before dash lunge.
        if ((state().tick_count % 3U) == 0U) {
            emit_burst_particles(pos, wope::Color{255U, 74U, 88U, 255U}, 2U, 15.0F, 45.0F, 0.20F);
        }
        if (boss.state_timer <= 0.0F) {
            boss.attack_state = 2U;
            boss.state_timer = 0.44F;
            emit_sfx(SfxKind::BossDash);
            wope::components::trigger_camera_shake(reg_, 0.18F, 2.5F);
            pulse_rings_.push_back(PulseRingFx{
                .center = pos,
                .radius = 48.0F,
                .color = wope::Color{242U, 54U, 76U, 255U},
                .life = 0.26F,
                .max_life = 0.26F,
            });
            radial_bursts_.push_back(RadialBurstFx{
                .center = pos,
                .inner_r = 8.0F,
                .outer_r = 32.0F,
                .ray_count = 10U,
                .phase = std::atan2(boss.dash_vel.y, boss.dash_vel.x),
                .color = wope::Color{255U, 96U, 108U, 255U},
                .life = 0.18F,
                .max_life = 0.18F,
            });
            trigger_speedlines(0.42F, 0.68F, wope::Color{244U, 62U, 82U, 255U});
        }
    } else if (boss.attack_state == 2U) {
        // High-speed crimson dash lunge!
        pos.x += boss.dash_vel.x * dt;
        pos.y += boss.dash_vel.y * dt;
        if ((state().tick_count % 2U) == 0U) {
            particles_.emit(wope::fx::Particle{
                .pos = pos,
                .vel = {0.0F, 0.0F},
                .color = wope::Color{228U, 42U, 66U, 255U},
                .life = 0.25F,
                .size = 3U,
            });
        }
        if ((state().tick_count % 4U) == 0U) {
            emit_smoke_plume(pos, 1U, wope::Color{38U, 18U, 26U, 255U},
                             wope::Color{104U, 34U, 48U, 255U}, wope::Color{178U, 114U, 128U, 255U},
                             0.75F, 1.15F, 4.0F);
        }
        if (boss.state_timer <= 0.0F) {
            // Release a crimson shockwave + ring on dash end, then move into spiral cast or stalk.
            pulse_rings_.push_back(PulseRingFx{
                .center = pos,
                .radius = 52.0F,
                .color = wope::Color{242U, 54U, 76U, 255U},
                .life = 0.30F,
                .max_life = 0.30F,
            });
            const wope::i32 ring_n = (boss.phase == 3U) ? 10 : 6;
            for (wope::i32 k = 0; k < ring_n; ++k) {
                const wope::f32 ang = static_cast<wope::f32>(k) * (wope::kTwoPi / static_cast<wope::f32>(ring_n));
                spawn_enemy_orb(pos, {std::cos(ang) * 102.0F, std::sin(ang) * 102.0F}, 16.0F, true);
            }
            boss.attack_state = 3U;
            boss.state_timer = (boss.phase == 3U) ? 2.1F : 1.5F;
            boss.shoot_timer = 0.12F;
        }
    } else {
        // Spiral bullet barrage while slowly drifting toward player.
        pos.x += dir.x * (enemy.move_speed * 0.45F) * dt;
        pos.y += dir.y * (enemy.move_speed * 0.45F) * dt;
        boss.shoot_timer -= dt;
        if (boss.shoot_timer <= 0.0F) {
            boss.shoot_timer = (boss.phase == 3U) ? 0.16F : 0.24F;
            boss.spiral_angle += 0.48F;
            const wope::i32 arms = (boss.phase == 3U) ? 4 : 3;
            for (wope::i32 a = 0; a < arms; ++a) {
                const wope::f32 ang =
                    boss.spiral_angle + static_cast<wope::f32>(a) * (wope::kTwoPi / static_cast<wope::f32>(arms));
                spawn_enemy_orb(pos, {std::cos(ang) * 106.0F, std::sin(ang) * 106.0F}, 15.0F, true);
            }
        }
        if (boss.state_timer <= 0.0F) {
            boss.attack_state = 0U;
            boss.state_timer = (boss.phase == 3U) ? 2.2F : 3.0F;
            boss.shoot_timer = 0.65F;
        }
    }

    pos = wope::spatial::resolve_circle_tilemap(tm, pos, enemy.radius);
    tf.position.x = pos.x - 16.0F;
    tf.position.y = pos.y - 16.0F;
    sprite.flip = (player_pos.x < pos.x) ? wope::FlipMode::Horizontal : wope::FlipMode::None;
}

void CrimsonSimulation::damage_enemy(entt::entity entity, wope::f32 amount,
                                     WeaponType source_weapon, wope::Vec2 knockback_vec,
                                     bool is_crit, bool record_weapon_damage) {
    if (!reg_.valid(entity) || !reg_.all_of<EnemyComponent>(entity)) {
        return;
    }
    auto& ec = reg_.get<EnemyComponent>(entity);
    const auto& tf = reg_.get<wope::components::TransformComponent>(entity);
    const wope::Vec2 pos = entity_center(tf, ec.is_boss ? 16.0F : 8.0F);

    const wope::f32 final_dmg = std::max(1.0F, amount);
    ec.hp -= final_dmg;
    ec.hit_flash_timer = 0.085F;

    const wope::f32 kb_scale = std::max(0.0F, 1.0F - ec.knockback_resist);
    ec.knockback_vel.x += knockback_vec.x * kb_scale;
    ec.knockback_vel.y += knockback_vec.y * kb_scale;

    if (record_weapon_damage) {
        state().weapon_damage[static_cast<wope::usize>(source_weapon)] +=
            static_cast<wope::u64>(std::round(final_dmg));
    }

    push_damage_number(
        {pos.x + (rng_.next_unit_f32() - 0.5F) * 8.0F, pos.y - (ec.is_boss ? 14.0F : 7.0F)},
        static_cast<wope::i32>(std::round(final_dmg)),
        is_crit ? wope::Color{252U, 214U, 66U, 255U} : wope::Color{245U, 245U, 250U, 255U},
        is_crit);

    const wope::Color flash_col =
        is_crit ? wope::Color{252U, 224U, 96U, 255U} : wope::Color{248U, 244U, 252U, 255U};
    emit_impact_flash(pos, flash_col, is_crit ? 9.5F : 6.0F);
    if (is_crit) {
        radial_bursts_.push_back(RadialBurstFx{
            .center = pos,
            .inner_r = 3.0F,
            .outer_r = 14.0F,
            .ray_count = 6U,
            .phase = rng_.next_unit_f32() * wope::kTwoPi,
            .color = wope::Color{252U, 214U, 66U, 255U},
            .life = 0.12F,
            .max_life = 0.12F,
        });
    }

    if (ec.hp <= 0.0F) {
        const EnemyComponent copy = ec;
        kill_enemy(entity, copy, pos);
    } else {
        emit_burst_particles(pos, wope::Color{224U, 54U, 72U, 255U}, is_crit ? 5U : 3U, 25.0F,
                             65.0F, 0.22F);
        emit_sfx(SfxKind::EnemyHit, is_crit ? 1.25F : 1.0F);
    }
}

void CrimsonSimulation::kill_enemy(entt::entity entity, const EnemyComponent& enemy, wope::Vec2 pos) {
    auto& gs = state();
    if (reg_.valid(entity)) {
        reg_.destroy(entity);
    }
    ++gs.kill_count;

    wope::Color burst_col{232U, 218U, 196U, 255U};
    wope::Color smoke_dark{38U, 34U, 46U, 255U};
    wope::Color smoke_mid{86U, 82U, 98U, 255U};
    wope::Color smoke_light{156U, 154U, 170U, 255U};
    if (enemy.kind == EnemyKind::Ghost) {
        burst_col = wope::Color{170U, 208U, 252U, 255U};
        smoke_dark = wope::Color{44U, 52U, 96U, 255U};
        smoke_mid = wope::Color{96U, 134U, 198U, 255U};
        smoke_light = wope::Color{178U, 214U, 252U, 255U};
    } else if (enemy.kind == EnemyKind::BloatFiend) {
        burst_col = wope::Color{168U, 242U, 92U, 255U};
        smoke_dark = wope::Color{38U, 66U, 34U, 255U};
        smoke_mid = wope::Color{94U, 158U, 62U, 255U};
        smoke_light = wope::Color{178U, 232U, 122U, 255U};
    } else if (enemy.kind == EnemyKind::InfernalSkull) {
        burst_col = wope::Color{250U, 142U, 46U, 255U};
        smoke_dark = wope::Color{42U, 24U, 24U, 255U};
        smoke_mid = wope::Color{116U, 54U, 36U, 255U};
        smoke_light = wope::Color{198U, 134U, 88U, 255U};
    } else if (enemy.kind == EnemyKind::Necromancer) {
        burst_col = wope::Color{110U, 214U, 255U, 255U};
        smoke_dark = wope::Color{46U, 28U, 72U, 255U};
        smoke_mid = wope::Color{96U, 78U, 168U, 255U};
        smoke_light = wope::Color{154U, 214U, 252U, 255U};
    } else if (enemy.kind == EnemyKind::VampireSpawn || enemy.is_boss) {
        burst_col = wope::Color{232U, 54U, 82U, 255U};
        smoke_dark = wope::Color{42U, 18U, 28U, 255U};
        smoke_mid = wope::Color{112U, 38U, 56U, 255U};
        smoke_light = wope::Color{188U, 118U, 132U, 255U};
    }
    emit_burst_particles(pos, burst_col, enemy.is_boss ? 28U : 8U, 30.0F,
                         enemy.is_boss ? 130.0F : 85.0F, enemy.is_boss ? 0.65F : 0.34F);
    emit_smoke_plume(pos, enemy.is_boss ? 7U : 2U, smoke_dark, smoke_mid, smoke_light,
                     enemy.is_boss ? 1.65F : 0.85F, enemy.is_boss ? 2.45F : 1.35F,
                     enemy.is_boss ? 5.5F : 3.5F);
    emit_sfx(SfxKind::EnemyDie, enemy.is_boss ? 0.65F : (0.92F + rng_.next_unit_f32() * 0.16F));

    if (enemy.kind == EnemyKind::FinalBoss) {
        gs.final_boss_defeated = true;
        gs.final_boss_entity = entt::null;
        gs.lightning_flash_timer = 0.65F;
        wope::components::trigger_camera_shake(reg_, 0.85F, 6.0F);
        emit_sfx(SfxKind::Victory);

        // Multi-lobe celebration fireballs around the vanquished Sovereign!
        for (wope::u32 i = 0U; i < 6U; ++i) {
            const wope::f32 ang = static_cast<wope::f32>(i) * (wope::kTwoPi / 6.0F);
            const wope::f32 dist = (i == 0U) ? 0.0F : 18.0F;
            explosions_.push_back(FireballExplosionFx{
                .center = {pos.x + std::cos(ang) * dist, pos.y + std::sin(ang) * dist},
                .max_radius = (i == 0U) ? 34.0F : 22.0F,
                .life = 0.85F + static_cast<wope::f32>(i) * 0.08F,
                .max_life = 0.85F + static_cast<wope::f32>(i) * 0.08F,
                .spin = static_cast<wope::f32>(i) * 1.1F,
            });
        }

        // Vanquish all remaining lesser monsters & enemy orbs in triumph!
        std::vector<entt::entity> leftover{};
        for (auto e : reg_.view<EnemyComponent>()) {
            leftover.push_back(e);
        }
        for (auto e : leftover) {
            if (reg_.valid(e)) {
                const auto& ltf = reg_.get<wope::components::TransformComponent>(e);
                emit_burst_particles(entity_center(ltf), wope::Color{252U, 198U, 72U, 255U}, 5U,
                                     30.0F, 90.0F, 0.45F);
                reg_.destroy(e);
                ++gs.kill_count;
            }
        }
        std::vector<entt::entity> leftover_orbs{};
        for (auto e : reg_.view<EnemyProjectileComponent>()) {
            leftover_orbs.push_back(e);
        }
        for (auto e : leftover_orbs) {
            if (reg_.valid(e)) {
                reg_.destroy(e);
            }
        }

        trigger_banner("VICTORY - LORD MALAKOR VANQUISHED!", 5.0F,
                       wope::Color{252U, 214U, 72U, 255U});
        gs.phase = GamePhase::Victory;
        return;
    }

    if (enemy.kind == EnemyKind::MiniBoss) {
        gs.mini_boss_defeated = true;
        wope::components::trigger_camera_shake(reg_, 0.40F, 3.5F);
        explosions_.push_back(FireballExplosionFx{
            .center = pos,
            .max_radius = 24.0F,
            .life = 0.65F,
            .max_life = 0.65F,
            .spin = 0.4F,
        });
        (void)spawn_pickup(pos, PickupKind::TreasureChest);
        (void)spawn_xp_gem({pos.x + 10.0F, pos.y}, XpGemTier::Red);
        trigger_banner("BLOOD WARDEN SLAIN - GRAB THE CHEST!", 3.0F,
                       wope::Color{252U, 214U, 72U, 255U});
        return;
    }

    // BloatFiend detonates into a 4-way acid nova on death!
    if (enemy.kind == EnemyKind::BloatFiend && gs.phase == GamePhase::Playing) {
        pulse_rings_.push_back(PulseRingFx{
            .center = pos,
            .radius = 28.0F,
            .color = wope::Color{168U, 242U, 92U, 255U},
            .life = 0.28F,
            .max_life = 0.28F,
        });
        emit_burst_particles(pos, wope::Color{188U, 252U, 108U, 255U}, 10U, 40.0F, 105.0F, 0.36F);
        const wope::f32 phase_off = (gs.kill_count & 1U) != 0U ? (wope::kPi * 0.25F) : 0.0F;
        for (wope::i32 k = 0; k < 4; ++k) {
            const wope::f32 ang = phase_off + static_cast<wope::f32>(k) * (wope::kTwoPi * 0.25F);
            spawn_enemy_orb(pos, {std::cos(ang) * 78.0F, std::sin(ang) * 78.0F}, 11.0F, false);
        }
    }

    (void)spawn_xp_gem(pos, enemy.drop_tier);
    // Small chance for heavy elites to drop a roast chicken.
    const bool is_heavy_elite =
        (enemy.kind == EnemyKind::Knight || enemy.kind == EnemyKind::Gargoyle ||
         enemy.kind == EnemyKind::Necromancer || enemy.kind == EnemyKind::VampireSpawn);
    if (is_heavy_elite && rng_.next_range(100U) < 14U) {
        (void)spawn_pickup({pos.x + 6.0F, pos.y - 4.0F}, PickupKind::RoastChicken);
    }
    merge_excess_gems();
}

void CrimsonSimulation::damage_player(wope::f32 raw_damage) {
    auto& p = player();
    if (p.invuln_timer > 0.0F || state().phase != GamePhase::Playing) {
        return;
    }
    const ComputedPlayerStats stats = compute_player_stats();
    const wope::f32 net_dmg = std::max(1.0F, raw_damage - stats.armor);
    p.hp = std::max(0.0F, p.hp - net_dmg);
    p.invuln_timer = kPlayerInvulnDuration;
    p.hit_flash_timer = 0.16F;
    state().impact_flash_timer = 0.22F;

    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    push_damage_number({pc.x, pc.y - 10.0F}, -static_cast<wope::i32>(std::round(net_dmg)),
                       wope::Color{255U, 78U, 92U, 255U}, false);
    emit_burst_particles(pc, wope::Color{240U, 52U, 70U, 255U}, 8U, 30.0F, 80.0F, 0.28F);
    wope::components::trigger_camera_shake(reg_, 0.22F, 3.0F);

    if (p.hp <= 0.0F) {
        emit_sfx(SfxKind::GameOver);
        state().phase = GamePhase::GameOver;
    } else {
        emit_sfx(SfxKind::PlayerHurt);
    }
}

void CrimsonSimulation::heal_player(wope::f32 amount) {
    if (amount <= 0.0F) {
        return;
    }
    auto& p = player();
    const wope::f32 before = p.hp;
    p.hp = std::min(p.max_hp, p.hp + amount);
    const wope::f32 gained = p.hp - before;
    if (gained >= 1.0F) {
        const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
        push_damage_number({ptf.position.x + 8.0F, ptf.position.y - 4.0F},
                           static_cast<wope::i32>(std::round(gained)),
                           wope::Color{96U, 242U, 134U, 255U}, false, true);
    }
}

entt::entity CrimsonSimulation::spawn_xp_gem(wope::Vec2 pos, XpGemTier tier, wope::u32 custom_xp) {
    const auto e = reg_.create();
    const wope::u32 idx =
        (tier == XpGemTier::Blue)
            ? prop_index::kGemBlue
            : (tier == XpGemTier::Green ? prop_index::kGemGreen : prop_index::kGemRed);
    reg_.emplace<wope::components::TransformComponent>(
        e, wope::components::TransformComponent{.position = {pos.x - 8.0F, pos.y - 8.0F, 0.0F}});
    reg_.emplace<wope::components::SpriteComponent>(
        e, wope::components::SpriteComponent{
               .texture = textures_.props,
               .source_rect = prop_source_rect(idx),
               .size = {16.0F, 16.0F},
               .sort_layer = 5,
               .visible = true,
           });
    reg_.emplace<XpGemComponent>(
        e, XpGemComponent{
               .tier = tier,
               .xp_value = custom_xp > 0U ? custom_xp : xp_gem_value(tier),
               .bob_phase = rng_.next_unit_f32() * wope::kTwoPi,
           });
    return e;
}

entt::entity CrimsonSimulation::spawn_pickup(wope::Vec2 pos, PickupKind kind) {
    const auto e = reg_.create();
    wope::u32 idx = prop_index::kChicken;
    switch (kind) {
        case PickupKind::RoastChicken:
            idx = prop_index::kChicken;
            break;
        case PickupKind::MagnetOrb:
            idx = prop_index::kMagnet;
            break;
        case PickupKind::HolyRosary:
            idx = prop_index::kRosary;
            break;
        case PickupKind::TreasureChest:
            idx = prop_index::kChest;
            break;
        default:
            break;
    }
    reg_.emplace<wope::components::TransformComponent>(
        e, wope::components::TransformComponent{.position = {pos.x - 8.0F, pos.y - 8.0F, 0.0F}});
    reg_.emplace<wope::components::SpriteComponent>(
        e, wope::components::SpriteComponent{
               .texture = textures_.props,
               .source_rect = prop_source_rect(idx),
               .size = {16.0F, 16.0F},
               .sort_layer = 8,
               .visible = true,
           });
    reg_.emplace<PickupComponent>(
        e, PickupComponent{
               .kind = kind,
               .bob_phase = rng_.next_unit_f32() * wope::kTwoPi,
               .lifetime = kind == PickupKind::TreasureChest ? 999.0F : 45.0F,
           });
    return e;
}

entt::entity CrimsonSimulation::spawn_torch(wope::Vec2 pos, wope::u32 slot_index) {
    return spawn_destructible(DestructiblePropKind::TorchBrazier, pos, slot_index, true);
}

entt::entity CrimsonSimulation::spawn_destructible(DestructiblePropKind kind, wope::Vec2 pos,
                                                   wope::u32 slot_index, bool is_torch_slot) {
    wope::f32 max_hp = 12.0F;
    wope::f32 radius = 6.5F;
    wope::f32 anim_dur = 0.36F;
    wope::f32 rubble_dur = 1.85F;

    switch (kind) {
        case DestructiblePropKind::TorchBrazier:
            max_hp = 10.0F;
            radius = 6.5F;
            anim_dur = 0.36F;
            rubble_dur = 1.85F;
            break;
        case DestructiblePropKind::WoodenCrate:
            max_hp = 16.0F;
            radius = 7.0F;
            anim_dur = 0.38F;
            rubble_dur = 1.75F;
            break;
        case DestructiblePropKind::CursedBarrel:
            max_hp = 14.0F;
            radius = 7.0F;
            anim_dur = 0.34F;
            rubble_dur = 2.30F;
            break;
        case DestructiblePropKind::BoneUrn:
            max_hp = 10.0F;
            radius = 6.0F;
            anim_dur = 0.32F;
            rubble_dur = 1.65F;
            break;
        case DestructiblePropKind::CrackedGravestone:
            max_hp = 24.0F;
            radius = 7.5F;
            anim_dur = 0.44F;
            rubble_dur = 2.15F;
            break;
        default:
            break;
    }

    const auto e = reg_.create();
    reg_.emplace<wope::components::TransformComponent>(
        e, wope::components::TransformComponent{.position = {pos.x - 8.0F, pos.y - 8.0F, 0.0F}});
    reg_.emplace<wope::components::SpriteComponent>(
        e, wope::components::SpriteComponent{
               .texture = textures_.props,
               .source_rect = prop_source_rect(destructible_prop_sprite_index(kind, 0U)),
               .size = {16.0F, 16.0F},
               .sort_layer = 9,
               .visible = true,
           });
    reg_.emplace<DestructiblePropComponent>(
        e, DestructiblePropComponent{
               .kind = kind,
               .state = DestructibleState::Intact,
               .hp = max_hp,
               .max_hp = max_hp,
               .radius = radius,
               .anim_duration = anim_dur,
               .rubble_duration = rubble_dur,
               .flicker_phase = rng_.next_unit_f32() * wope::kTwoPi,
               .spawn_slot = slot_index,
               .is_torch_slot = is_torch_slot,
               .loot_spawned = false,
           });
    return e;
}

void CrimsonSimulation::damage_destructible(entt::entity entity, wope::f32 amount) {
    if (!reg_.valid(entity) || !reg_.all_of<DestructiblePropComponent>(entity)) {
        return;
    }
    auto& dp = reg_.get<DestructiblePropComponent>(entity);
    if (dp.state == DestructibleState::Breaking || dp.state == DestructibleState::Rubble) {
        return;
    }

    dp.hp -= std::max(1.0F, amount);
    dp.hit_flash_timer = 0.09F;
    dp.shake_timer = 0.14F;

    const auto& tf = reg_.get<wope::components::TransformComponent>(entity);
    const wope::Vec2 pos = entity_center(tf);

    if (dp.hp <= 0.0F) {
        begin_destructible_break(entity);
        return;
    }

    // Material chip feedback on non-lethal hits.
    wope::Color chip_col{184U, 134U, 82U, 255U};
    switch (dp.kind) {
        case DestructiblePropKind::TorchBrazier:
            chip_col = wope::Color{248U, 162U, 54U, 255U};
            break;
        case DestructiblePropKind::WoodenCrate:
            chip_col = wope::Color{166U, 112U, 66U, 255U};
            break;
        case DestructiblePropKind::CursedBarrel:
            chip_col = wope::Color{252U, 92U, 108U, 255U};
            break;
        case DestructiblePropKind::BoneUrn:
            chip_col = wope::Color{232U, 224U, 202U, 255U};
            break;
        case DestructiblePropKind::CrackedGravestone:
            chip_col = wope::Color{144U, 152U, 174U, 255U};
            break;
        default:
            break;
    }
    emit_burst_particles(pos, chip_col, 4U, 22.0F, 58.0F, 0.22F);
    emit_impact_flash(pos, chip_col, 5.5F);

    // Transition to cracked/damaged visual stage when <= 55% HP.
    if (dp.state == DestructibleState::Intact && dp.hp <= dp.max_hp * 0.55F) {
        dp.state = DestructibleState::Damaged;
        if (reg_.all_of<wope::components::SpriteComponent>(entity)) {
            auto& sp = reg_.get<wope::components::SpriteComponent>(entity);
            sp.source_rect = prop_source_rect(destructible_prop_sprite_index(dp.kind, 1U));
        }
        emit_smoke_plume(pos, 1U, wope::Color{44U, 40U, 52U, 255U},
                         wope::Color{96U, 92U, 108U, 255U}, wope::Color{166U, 164U, 178U, 255U},
                         0.95F, 1.35F, 3.0F);
    }
}

void CrimsonSimulation::begin_destructible_break(entt::entity entity) {
    if (!reg_.valid(entity) || !reg_.all_of<DestructiblePropComponent>(entity)) {
        return;
    }

    DestructiblePropKind kind = DestructiblePropKind::TorchBrazier;
    bool should_spawn_loot = false;
    wope::Vec2 pos{};
    {
        auto& dp = reg_.get<DestructiblePropComponent>(entity);
        if (dp.state == DestructibleState::Breaking || dp.state == DestructibleState::Rubble) {
            return;
        }
        kind = dp.kind;
        should_spawn_loot = !dp.loot_spawned;
        const auto& tf = reg_.get<wope::components::TransformComponent>(entity);
        pos = entity_center(tf);

        // Transition into multi-frame progressive destruction animation (never instant pop-out!).
        dp.state = DestructibleState::Breaking;
        dp.hp = 0.0F;
        dp.anim_timer = 0.0F;
        dp.smoke_emit_timer = 0.16F;
        dp.shake_timer = 0.16F;
        dp.loot_spawned = true;
    }

    if (reg_.all_of<wope::components::SpriteComponent>(entity)) {
        auto& sp = reg_.get<wope::components::SpriteComponent>(entity);
        sp.source_rect = prop_source_rect(destructible_prop_sprite_index(kind, 2U));
        sp.sort_layer = 7;
    }

    // Material-tailored multi-layered debris shards, radial burst, pulse ring & lingering smoke.
    switch (kind) {
        case DestructiblePropKind::TorchBrazier: {
            emit_sfx(SfxKind::TorchBreak);
            emit_burst_particles(pos, wope::Color{248U, 152U, 48U, 255U}, 10U, 30.0F, 88.0F, 0.38F);
            emit_burst_particles(pos, wope::Color{114U, 126U, 146U, 255U}, 6U, 24.0F, 68.0F, 0.34F);
            radial_bursts_.push_back(RadialBurstFx{
                .center = pos,
                .inner_r = 4.0F,
                .outer_r = 20.0F,
                .ray_count = 10U,
                .phase = rng_.next_unit_f32() * wope::kTwoPi,
                .color = wope::Color{252U, 206U, 82U, 255U},
                .life = 0.18F,
                .max_life = 0.18F,
            });
            pulse_rings_.push_back(PulseRingFx{
                .center = pos,
                .radius = 22.0F,
                .color = wope::Color{248U, 144U, 48U, 255U},
                .life = 0.22F,
                .max_life = 0.22F,
            });
            emit_smoke_plume(pos, 5U, wope::Color{40U, 34U, 42U, 255U},
                             wope::Color{96U, 86U, 96U, 255U}, wope::Color{174U, 166U, 176U, 255U},
                             1.60F, 2.35F, 4.0F);
            break;
        }
        case DestructiblePropKind::WoodenCrate: {
            emit_sfx(SfxKind::PropBreak, 1.05F);
            emit_burst_particles(pos, wope::Color{166U, 112U, 66U, 255U}, 11U, 32.0F, 92.0F, 0.42F);
            emit_burst_particles(pos, wope::Color{116U, 72U, 42U, 255U}, 7U, 20.0F, 64.0F, 0.36F);
            radial_bursts_.push_back(RadialBurstFx{
                .center = pos,
                .inner_r = 4.0F,
                .outer_r = 18.0F,
                .ray_count = 8U,
                .phase = rng_.next_unit_f32() * wope::kTwoPi,
                .color = wope::Color{216U, 168U, 108U, 255U},
                .life = 0.16F,
                .max_life = 0.16F,
            });
            pulse_rings_.push_back(PulseRingFx{
                .center = pos,
                .radius = 20.0F,
                .color = wope::Color{188U, 140U, 88U, 255U},
                .life = 0.20F,
                .max_life = 0.20F,
            });
            emit_smoke_plume(pos, 5U, wope::Color{54U, 44U, 42U, 255U},
                             wope::Color{112U, 98U, 92U, 255U}, wope::Color{182U, 172U, 164U, 255U},
                             1.55F, 2.25F, 4.0F);
            break;
        }
        case DestructiblePropKind::CursedBarrel: {
            detonate_cursed_barrel(pos);
            break;
        }
        case DestructiblePropKind::BoneUrn: {
            emit_sfx(SfxKind::PropBreak, 1.32F);
            emit_burst_particles(pos, wope::Color{232U, 224U, 202U, 255U}, 10U, 30.0F, 86.0F, 0.38F);
            emit_burst_particles(pos, wope::Color{156U, 82U, 218U, 255U}, 6U, 26.0F, 72.0F, 0.34F);
            radial_bursts_.push_back(RadialBurstFx{
                .center = pos,
                .inner_r = 3.0F,
                .outer_r = 20.0F,
                .ray_count = 10U,
                .phase = rng_.next_unit_f32() * wope::kTwoPi,
                .color = wope::Color{198U, 138U, 252U, 255U},
                .life = 0.18F,
                .max_life = 0.18F,
            });
            pulse_rings_.push_back(PulseRingFx{
                .center = pos,
                .radius = 22.0F,
                .color = wope::Color{174U, 114U, 238U, 255U},
                .life = 0.22F,
                .max_life = 0.22F,
            });
            emit_smoke_plume(pos, 5U, wope::Color{44U, 32U, 64U, 255U},
                             wope::Color{104U, 84U, 146U, 255U}, wope::Color{188U, 178U, 214U, 255U},
                             1.55F, 2.30F, 4.0F);
            break;
        }
        case DestructiblePropKind::CrackedGravestone: {
            emit_sfx(SfxKind::PropBreak, 0.72F);
            wope::components::trigger_camera_shake(reg_, 0.10F, 1.4F);
            emit_burst_particles(pos, wope::Color{144U, 152U, 174U, 255U}, 12U, 26.0F, 82.0F, 0.44F);
            emit_burst_particles(pos, wope::Color{86U, 92U, 112U, 255U}, 8U, 18.0F, 56.0F, 0.40F);
            radial_bursts_.push_back(RadialBurstFx{
                .center = pos,
                .inner_r = 4.0F,
                .outer_r = 22.0F,
                .ray_count = 10U,
                .phase = rng_.next_unit_f32() * wope::kTwoPi,
                .color = wope::Color{194U, 202U, 222U, 255U},
                .life = 0.20F,
                .max_life = 0.20F,
            });
            pulse_rings_.push_back(PulseRingFx{
                .center = pos,
                .radius = 24.0F,
                .color = wope::Color{144U, 152U, 174U, 255U},
                .life = 0.24F,
                .max_life = 0.24F,
            });
            emit_smoke_plume(pos, 6U, wope::Color{44U, 46U, 58U, 255U},
                             wope::Color{98U, 102U, 118U, 255U}, wope::Color{174U, 178U, 194U, 255U},
                             1.70F, 2.45F, 4.5F);
            break;
        }
        default:
            break;
    }

    // Spawn loot once (preserving exact Torch Brazier loot table!), skipping if a barrel blast
    // already vanquished FinalBoss and transitioned to Victory.
    if (should_spawn_loot && state().phase != GamePhase::Victory) {
        const wope::u32 roll = rng_.next_range(100U);
        switch (kind) {
            case DestructiblePropKind::TorchBrazier:
                if (roll < 42U) {
                    (void)spawn_pickup(pos, PickupKind::RoastChicken);
                } else if (roll < 72U) {
                    (void)spawn_pickup(pos, PickupKind::MagnetOrb);
                } else if (roll < 90U) {
                    (void)spawn_pickup(pos, PickupKind::HolyRosary);
                } else {
                    (void)spawn_xp_gem(pos, XpGemTier::Red);
                }
                break;
            case DestructiblePropKind::WoodenCrate:
                if (roll < 26U) {
                    (void)spawn_pickup(pos, PickupKind::RoastChicken);
                } else if (roll < 76U) {
                    (void)spawn_xp_gem(pos, XpGemTier::Green);
                } else {
                    (void)spawn_xp_gem(pos, XpGemTier::Blue);
                }
                break;
            case DestructiblePropKind::CursedBarrel:
                if (roll < 30U) {
                    (void)spawn_xp_gem(pos, XpGemTier::Red);
                } else if (roll < 75U) {
                    (void)spawn_xp_gem(pos, XpGemTier::Green);
                }
                break;
            case DestructiblePropKind::BoneUrn:
                if (roll < 18U) {
                    (void)spawn_pickup(pos, PickupKind::MagnetOrb);
                } else if (roll < 62U) {
                    (void)spawn_xp_gem(pos, XpGemTier::Green);
                } else {
                    (void)spawn_xp_gem(pos, XpGemTier::Blue);
                }
                break;
            case DestructiblePropKind::CrackedGravestone:
                if (roll < 14U) {
                    (void)spawn_pickup(pos, PickupKind::HolyRosary);
                } else if (roll < 44U) {
                    (void)spawn_xp_gem(pos, XpGemTier::Red);
                } else {
                    (void)spawn_xp_gem(pos, XpGemTier::Green);
                }
                break;
            default:
                break;
        }
    }
}

void CrimsonSimulation::detonate_cursed_barrel(wope::Vec2 center) {
    constexpr wope::f32 kBlastRadius = 58.0F;
    constexpr wope::f32 kChainRadius = 48.0F;
    const ComputedPlayerStats stats = compute_player_stats();
    const wope::f32 blast_dmg = 58.0F * stats.might_mult;

    emit_sfx(SfxKind::BarrelExplode, 0.94F + rng_.next_unit_f32() * 0.12F);
    wope::components::trigger_camera_shake(reg_, 0.28F, 3.4F);

    explosions_.push_back(FireballExplosionFx{
        .center = center,
        .max_radius = 22.0F,
        .life = 0.52F,
        .max_life = 0.52F,
        .spin = rng_.next_unit_f32() * wope::kTwoPi,
    });
    pulse_rings_.push_back(PulseRingFx{
        .center = center,
        .radius = kBlastRadius,
        .color = wope::Color{252U, 118U, 46U, 255U},
        .life = 0.30F,
        .max_life = 0.30F,
    });
    pulse_rings_.push_back(PulseRingFx{
        .center = center,
        .radius = kBlastRadius * 0.65F,
        .color = wope::Color{252U, 214U, 72U, 255U},
        .life = 0.22F,
        .max_life = 0.22F,
    });
    radial_bursts_.push_back(RadialBurstFx{
        .center = center,
        .inner_r = 6.0F,
        .outer_r = 34.0F,
        .ray_count = 14U,
        .phase = rng_.next_unit_f32() * wope::kTwoPi,
        .color = wope::Color{255U, 224U, 108U, 255U},
        .life = 0.22F,
        .max_life = 0.22F,
    });
    emit_burst_particles(center, wope::Color{252U, 134U, 44U, 255U}, 14U, 42.0F, 125.0F, 0.48F);
    emit_burst_particles(center, wope::Color{116U, 58U, 46U, 255U}, 10U, 28.0F, 92.0F, 0.42F);
    emit_smoke_plume(center, 8U, wope::Color{28U, 22U, 28U, 255U},
                     wope::Color{78U, 64U, 70U, 255U}, wope::Color{164U, 154U, 162U, 255U},
                     1.75F, 2.50F, 5.0F);

    // AoE splash damage to nearby enemies!
    std::vector<entt::entity> enemies{};
    for (auto e : reg_.view<EnemyComponent>()) {
        enemies.push_back(e);
    }
    for (auto e : enemies) {
        if (!reg_.valid(e)) {
            continue;
        }
        const auto& ec = reg_.get<EnemyComponent>(e);
        const auto& etf = reg_.get<wope::components::TransformComponent>(e);
        const wope::Vec2 ep = entity_center(etf, ec.is_boss ? 16.0F : 8.0F);
        const wope::f32 dx = ep.x - center.x;
        const wope::f32 dy = ep.y - center.y;
        const wope::f32 reach = kBlastRadius + ec.radius;
        if (dx * dx + dy * dy <= reach * reach) {
            const wope::Vec2 dir = normalize_or_default({dx, dy});
            damage_enemy(e, blast_dmg, WeaponType::Lightning, {dir.x * 135.0F, dir.y * 135.0F},
                         true, false);
        }
    }

    // Chain-detonate nearby living destructibles (barrels/crates/urns)!
    std::vector<entt::entity> nearby_props{};
    for (auto t : reg_.view<DestructiblePropComponent>()) {
        const auto& dp = reg_.get<DestructiblePropComponent>(t);
        if (dp.state == DestructibleState::Intact || dp.state == DestructibleState::Damaged) {
            nearby_props.push_back(t);
        }
    }
    for (auto t : nearby_props) {
        if (!reg_.valid(t)) {
            continue;
        }
        const auto& dtf = reg_.get<wope::components::TransformComponent>(t);
        const wope::Vec2 tp = entity_center(dtf);
        const wope::f32 dx = tp.x - center.x;
        const wope::f32 dy = tp.y - center.y;
        if (dx * dx + dy * dy <= kChainRadius * kChainRadius) {
            damage_destructible(t, 24.0F);
        }
    }
}

void CrimsonSimulation::trigger_rosary_blast() {
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    state().lightning_flash_timer = 0.45F;
    emit_sfx(SfxKind::RosaryBlast);
    wope::components::trigger_camera_shake(reg_, 0.38F, 4.0F);
    trigger_speedlines(0.45F, 0.72F, wope::Color{252U, 232U, 128U, 255U});
    pulse_rings_.push_back(PulseRingFx{
        .center = pc,
        .radius = 180.0F,
        .color = wope::Color{252U, 232U, 128U, 255U},
        .life = 0.35F,
        .max_life = 0.35F,
    });
    radial_bursts_.push_back(RadialBurstFx{
        .center = pc,
        .inner_r = 12.0F,
        .outer_r = 72.0F,
        .ray_count = 16U,
        .phase = 0.0F,
        .color = wope::Color{252U, 232U, 128U, 255U},
        .life = 0.28F,
        .max_life = 0.28F,
    });

    std::vector<entt::entity> enemies{};
    for (auto e : reg_.view<EnemyComponent>()) {
        enemies.push_back(e);
    }
    for (auto e : enemies) {
        if (!reg_.valid(e)) {
            continue;
        }
        const auto& ec = reg_.get<EnemyComponent>(e);
        const auto& etf = reg_.get<wope::components::TransformComponent>(e);
        const wope::Vec2 ep = entity_center(etf, ec.is_boss ? 16.0F : 8.0F);
        const wope::f32 dx = ep.x - pc.x;
        const wope::f32 dy = ep.y - pc.y;
        if (dx * dx + dy * dy <= 215.0F * 215.0F) {
            const wope::f32 blast_dmg = ec.is_boss ? 160.0F : 9999.0F;
            damage_enemy(e, blast_dmg, WeaponType::Lightning, {0.0F, 0.0F}, true);
        }
    }
    trigger_banner("HOLY ROSARY - EVIL PURGED!", 2.2F, wope::Color{252U, 232U, 128U, 255U});
}

void CrimsonSimulation::update_pickups_and_gems(wope::f32 dt) {
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);
    const ComputedPlayerStats stats = compute_player_stats();
    const bool global_magnet = player().magnet_surge_timer > 0.0F;

    // 1. XP Gems
    std::vector<entt::entity> collected_gems{};
    auto gview = reg_.view<XpGemComponent, wope::components::TransformComponent,
                           wope::components::SpriteComponent>();
    for (auto e : gview) {
        auto& gem = gview.get<XpGemComponent>(e);
        auto& tf = gview.get<wope::components::TransformComponent>(e);
        auto& sp = gview.get<wope::components::SpriteComponent>(e);
        gem.bob_phase += dt * 4.5F;
        sp.origin.y = gem.magnetized ? 0.0F : std::round(std::sin(gem.bob_phase));
        wope::Vec2 pos = entity_center(tf);

        const wope::f32 dx = pc.x - pos.x;
        const wope::f32 dy = pc.y - pos.y;
        const wope::f32 dist_sq = dx * dx + dy * dy;

        if (global_magnet || dist_sq <= stats.pickup_radius * stats.pickup_radius) {
            gem.magnetized = true;
        }

        if (gem.magnetized) {
            gem.magnet_speed = std::min(280.0F, gem.magnet_speed + 420.0F * dt);
            const wope::f32 dist = std::sqrt(std::max(0.001F, dist_sq));
            pos.x += (dx / dist) * gem.magnet_speed * dt;
            pos.y += (dy / dist) * gem.magnet_speed * dt;
            tf.position.x = pos.x - 8.0F;
            tf.position.y = pos.y - 8.0F;
        }

        if (dist_sq <= 11.0F * 11.0F) {
            collected_gems.push_back(e);
        }
    }

    wope::u32 gained_xp = 0U;
    for (auto e : collected_gems) {
        if (reg_.valid(e)) {
            gained_xp += reg_.get<XpGemComponent>(e).xp_value;
            reg_.destroy(e);
        }
    }
    if (gained_xp > 0U) {
        auto& gs = state();
        gs.xp_combo_count = std::min<wope::u32>(12U, gs.xp_combo_count + 1U);
        gs.xp_combo_timer = 0.55F;
        emit_sfx(SfxKind::XpPickup, 0.92F + static_cast<wope::f32>(gs.xp_combo_count) * 0.055F);
        grant_xp(gained_xp);
    }

    // 2. World Pickups (Chicken, Magnet, Rosary, Treasure Chest)
    std::vector<entt::entity> expired_or_taken{};
    auto pview = reg_.view<PickupComponent, wope::components::TransformComponent,
                           wope::components::SpriteComponent>();
    for (auto e : pview) {
        auto& pk = pview.get<PickupComponent>(e);
        auto& tf = pview.get<wope::components::TransformComponent>(e);
        auto& sp = pview.get<wope::components::SpriteComponent>(e);
        pk.bob_phase += dt * 4.0F;
        sp.origin.y = std::round(std::sin(pk.bob_phase));
        pk.lifetime -= dt;
        if (pk.lifetime <= 0.0F) {
            expired_or_taken.push_back(e);
            continue;
        }
        const wope::Vec2 pos = entity_center(tf);
        const wope::f32 dx = pc.x - pos.x;
        const wope::f32 dy = pc.y - pos.y;
        if (dx * dx + dy * dy <= 14.0F * 14.0F) {
            const PickupKind kind = pk.kind;
            expired_or_taken.push_back(e);
            switch (kind) {
                case PickupKind::RoastChicken:
                    heal_player(35.0F);
                    emit_sfx(SfxKind::PickupHeal);
                    break;
                case PickupKind::MagnetOrb: {
                    player().magnet_surge_timer = 1.6F;
                    for (auto g : reg_.view<XpGemComponent>()) {
                        reg_.get<XpGemComponent>(g).magnetized = true;
                    }
                    emit_sfx(SfxKind::PickupMagnet);
                    trigger_speedlines(0.50F, 0.58F, wope::Color{96U, 206U, 255U, 255U});
                    trigger_banner("MAGNET SURGE!", 1.8F, wope::Color{96U, 206U, 255U, 255U});
                    break;
                }
                case PickupKind::HolyRosary:
                    trigger_rosary_blast();
                    break;
                case PickupKind::TreasureChest:
                    heal_player(35.0F);
                    emit_sfx(SfxKind::ChestOpen);
                    trigger_speedlines(0.55F, 0.72F, wope::Color{252U, 214U, 72U, 255U});
                    trigger_banner("TREASURE CHEST - BONUS UPGRADE!", 2.6F,
                                   wope::Color{252U, 214U, 72U, 255U});
                    ++state().pending_level_ups;
                    if (state().phase == GamePhase::Playing) {
                        open_level_up_draft();
                    }
                    break;
                default:
                    break;
            }
        }
    }
    for (auto e : expired_or_taken) {
        if (reg_.valid(e)) {
            reg_.destroy(e);
        }
    }
}

void CrimsonSimulation::grant_xp(wope::u32 amount) {
    auto& p = player();
    auto& gs = state();
    p.xp += amount;
    while (p.xp >= p.xp_to_next) {
        p.xp -= p.xp_to_next;
        ++p.level;
        p.xp_to_next = xp_required_for_level(p.level);
        ++gs.pending_level_ups;
    }
    if (gs.pending_level_ups > 0U && gs.phase == GamePhase::Playing) {
        open_level_up_draft();
    }
}

void CrimsonSimulation::grant_weapon_level(WeaponType weapon, wope::u8 level) {
    inventory().weapon_levels[static_cast<wope::usize>(weapon)] = level;
}

void CrimsonSimulation::grant_passive_level(PassiveType passive, wope::u8 level) {
    inventory().passive_levels[static_cast<wope::usize>(passive)] = level;
}

void CrimsonSimulation::open_level_up_draft() {
    auto& gs = state();
    build_upgrade_choices();
    if (gs.choice_count == 0U) {
        gs.pending_level_ups = 0U;
        return;
    }
    gs.selected_choice = 0U;
    gs.phase = GamePhase::LevelUp;
    trigger_speedlines(0.55F, 0.72F, wope::Color{252U, 214U, 72U, 255U});
    if (player_entity_ != entt::null && reg_.valid(player_entity_)) {
        const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
        const wope::Vec2 pc = entity_center(ptf);
        pulse_rings_.push_back(PulseRingFx{
            .center = pc,
            .radius = 42.0F,
            .color = wope::Color{252U, 214U, 72U, 255U},
            .life = 0.30F,
            .max_life = 0.30F,
        });
    }
    emit_sfx(SfxKind::LevelUp);
}

void CrimsonSimulation::build_upgrade_choices() {
    auto& gs = state();
    const auto& inv = inventory();
    gs.choice_count = 0U;

    std::vector<UpgradeChoice> evolutions{};
    std::vector<UpgradeChoice> pool{};

    // 1. Check eligible Weapon Evolutions (Lv 5 weapon + Lv >= 1 synergy passive).
    for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
        const auto wt = static_cast<WeaponType>(i);
        const wope::u8 lv = inv.weapon_levels[i];
        const auto& meta = weapon_meta(wt);
        const wope::u8 syn_lv = inv.passive_levels[static_cast<wope::usize>(meta.synergy_passive)];
        if (lv == kMaxWeaponLevel && syn_lv >= 1U) {
            evolutions.push_back(UpgradeChoice{
                .is_weapon = true,
                .is_evolution = true,
                .is_new = false,
                .weapon = wt,
                .target_level = kEvolvedWeaponLevel,
                .title = meta.evolved_name,
                .detail = weapon_upgrade_detail(wt, kEvolvedWeaponLevel),
            });
        } else if (lv < kMaxWeaponLevel) {
            const UpgradeChoice c{
                .is_weapon = true,
                .is_evolution = false,
                .is_new = (lv == 0U),
                .weapon = wt,
                .target_level = static_cast<wope::u32>(lv) + 1U,
                .title = meta.name,
                .detail = weapon_upgrade_detail(wt, static_cast<wope::u32>(lv) + 1U),
            };
            pool.push_back(c);
            // Slightly weight owned weapons so players reliably push them toward evolution.
            if (lv > 0U) {
                pool.push_back(c);
            }
        }
    }

    // 2. Add eligible Passives.
    for (wope::u32 i = 0U; i < static_cast<wope::u32>(PassiveType::Count); ++i) {
        const auto pt = static_cast<PassiveType>(i);
        const auto& meta = passive_meta(pt);
        const wope::u8 lv = inv.passive_levels[i];
        if (lv < meta.max_level) {
            pool.push_back(UpgradeChoice{
                .is_weapon = false,
                .is_evolution = false,
                .is_new = (lv == 0U),
                .passive = pt,
                .target_level = static_cast<wope::u32>(lv) + 1U,
                .title = meta.name,
                .detail = meta.short_desc,
            });
        }
    }

    // Guarantee any ready Evolution appears in slot 0!
    if (!evolutions.empty()) {
        const wope::u32 idx = rng_.next_range(static_cast<wope::u32>(evolutions.size()));
        gs.choices[gs.choice_count++] = evolutions[idx];
    }

    // Pick unique remaining choices from weighted pool.
    auto already_picked = [&](const UpgradeChoice& c) -> bool {
        for (wope::u32 i = 0U; i < gs.choice_count; ++i) {
            if (gs.choices[i].is_weapon == c.is_weapon) {
                if (c.is_weapon && gs.choices[i].weapon == c.weapon) {
                    return true;
                }
                if (!c.is_weapon && gs.choices[i].passive == c.passive) {
                    return true;
                }
            }
        }
        return false;
    };

    for (wope::u32 tries = 0U; tries < 48U && gs.choice_count < kMaxUpgradeChoices && !pool.empty();
         ++tries) {
        const wope::u32 pick = rng_.next_range(static_cast<wope::u32>(pool.size()));
        if (!already_picked(pool[pick])) {
            gs.choices[gs.choice_count++] = pool[pick];
        }
    }

    // Fallback when every weapon & passive is maxed: Crimson Banquet!
    if (gs.choice_count == 0U) {
        gs.choices[0] = UpgradeChoice{
            .is_weapon = false,
            .is_evolution = false,
            .is_new = false,
            .passive = PassiveType::HollowHeart,
            .target_level = kBanquetUpgradeLevel,
            .title = "CRIMSON BANQUET",
            .detail = "HEAL 40 HP & +10% MIGHT",
        };
        gs.choice_count = 1U;
    }
}

bool CrimsonSimulation::select_upgrade(wope::u32 choice_index) {
    auto& gs = state();
    if (gs.phase != GamePhase::LevelUp || choice_index >= gs.choice_count) {
        return false;
    }

    const UpgradeChoice chosen = gs.choices[choice_index];
    auto& inv = inventory();
    auto& p = player();

    if (chosen.target_level == kBanquetUpgradeLevel) {
        heal_player(40.0F);
        p.base_might += 0.10F;
        emit_sfx(SfxKind::UpgradePick);
        trigger_speedlines(0.35F, 0.55F, wope::Color{252U, 214U, 72U, 255U});
    } else if (chosen.is_weapon) {
        const wope::usize idx = static_cast<wope::usize>(chosen.weapon);
        inv.weapon_levels[idx] = static_cast<wope::u8>(chosen.target_level);
        inv.weapon_cooldowns[idx] = std::min(inv.weapon_cooldowns[idx], 0.15F);
        if (chosen.is_evolution) {
            emit_sfx(SfxKind::Evolution);
            gs.lightning_flash_timer = 0.32F;
            trigger_speedlines(0.65F, 0.88F, wope::Color{252U, 214U, 72U, 255U});
            trigger_banner(std::string("EVOLVED: ") + std::string(chosen.title) + "!", 2.8F,
                           wope::Color{252U, 214U, 72U, 255U});
        } else {
            emit_sfx(SfxKind::UpgradePick);
            trigger_speedlines(0.32F, 0.52F, wope::Color{235U, 246U, 255U, 255U});
        }
    } else {
        const wope::usize idx = static_cast<wope::usize>(chosen.passive);
        inv.passive_levels[idx] = static_cast<wope::u8>(chosen.target_level);
        if (chosen.passive == PassiveType::HollowHeart) {
            p.max_hp += 25.0F;
            heal_player(25.0F);
        }
        emit_sfx(SfxKind::UpgradePick);
        trigger_speedlines(0.32F, 0.50F, wope::Color{174U, 232U, 255U, 255U});
    }

    if (gs.pending_level_ups > 0U) {
        --gs.pending_level_ups;
    }

    if (gs.pending_level_ups > 0U) {
        open_level_up_draft();
    } else {
        gs.phase = GamePhase::Playing;
    }
    return true;
}

void CrimsonSimulation::merge_excess_gems() {
    struct GemEntry {
        entt::entity entity{entt::null};
        wope::f32 dist_sq{0.0F};
    };
    const wope::Vec2 pc =
        (player_entity_ != entt::null && reg_.valid(player_entity_))
            ? entity_center(reg_.get<wope::components::TransformComponent>(player_entity_))
            : arena_.player_spawn;

    auto view = reg_.view<XpGemComponent, wope::components::TransformComponent>();
    std::vector<GemEntry> gems{};
    for (auto e : view) {
        if (!view.get<XpGemComponent>(e).magnetized) {
            const wope::Vec2 gp = entity_center(view.get<wope::components::TransformComponent>(e));
            const wope::f32 dx = gp.x - pc.x;
            const wope::f32 dy = gp.y - pc.y;
            gems.push_back(GemEntry{.entity = e, .dist_sq = dx * dx + dy * dy});
        }
    }
    if (gems.size() <= kMaxGroundGems) {
        return;
    }
    // Consolidate the 10 unmagnetized gems farthest from the player into one high-value Red Gem.
    const wope::usize merge_count = std::min<wope::usize>(10U, gems.size());
    std::nth_element(gems.begin(), gems.begin() + static_cast<std::ptrdiff_t>(merge_count),
                     gems.end(),
                     [](const GemEntry& a, const GemEntry& b) { return a.dist_sq > b.dist_sq; });

    wope::u32 merged_xp = 0U;
    const wope::Vec2 merged_pos =
        entity_center(reg_.get<wope::components::TransformComponent>(gems[0].entity));
    for (wope::usize i = 0U; i < merge_count; ++i) {
        merged_xp += reg_.get<XpGemComponent>(gems[i].entity).xp_value;
        reg_.destroy(gems[i].entity);
    }
    (void)spawn_xp_gem(merged_pos, XpGemTier::Red, merged_xp);
}

void CrimsonSimulation::update_destructibles(wope::f32 dt) {
    std::vector<entt::entity> expired{};
    auto dview = reg_.view<DestructiblePropComponent, wope::components::TransformComponent,
                           wope::components::SpriteComponent>();
    for (auto e : dview) {
        auto& dp = dview.get<DestructiblePropComponent>(e);
        const auto& tf = dview.get<wope::components::TransformComponent>(e);
        auto& sp = dview.get<wope::components::SpriteComponent>(e);

        if (dp.hit_flash_timer > 0.0F) {
            dp.hit_flash_timer = std::max(0.0F, dp.hit_flash_timer - dt);
        }
        if (dp.orbital_hit_cd > 0.0F) {
            dp.orbital_hit_cd = std::max(0.0F, dp.orbital_hit_cd - dt);
        }
        if (dp.shake_timer > 0.0F) {
            dp.shake_timer = std::max(0.0F, dp.shake_timer - dt);
            const wope::f32 dir = ((state().tick_count & 1U) == 0U) ? 1.0F : -1.0F;
            sp.origin.x = dp.shake_timer > 0.0F ? dir : 0.0F;
        } else {
            sp.origin.x = 0.0F;
        }

        if (dp.state == DestructibleState::Intact) {
            // Animate living TorchBrazier flames with a crisp 2-frame flicker.
            if (dp.kind == DestructiblePropKind::TorchBrazier) {
                dp.flicker_phase += dt * 7.5F;
                const bool alt = (static_cast<wope::i32>(dp.flicker_phase) & 1) != 0;
                sp.source_rect = prop_source_rect(
                    alt ? prop_index::kTorchFlicker : destructible_prop_sprite_index(dp.kind, 0U));
            }
            continue;
        }

        if (dp.state == DestructibleState::Damaged) {
            // Damaged CursedBarrel periodically vents warning ember smoke!
            if (dp.kind == DestructiblePropKind::CursedBarrel) {
                dp.smoke_emit_timer -= dt;
                if (dp.smoke_emit_timer <= 0.0F) {
                    dp.smoke_emit_timer = 0.45F;
                    emit_smoke_plume(entity_center(tf), 1U, wope::Color{42U, 26U, 30U, 255U},
                                     wope::Color{96U, 54U, 58U, 255U},
                                     wope::Color{174U, 146U, 152U, 255U}, 1.0F, 1.4F, 3.0F);
                }
            }
            continue;
        }

        const wope::Vec2 pos = entity_center(tf);

        if (dp.state == DestructibleState::Breaking) {
            dp.anim_timer += dt;
            // Subtle progressive vertical settle during collapse.
            const wope::f32 t = std::clamp(dp.anim_timer / std::max(0.05F, dp.anim_duration), 0.0F,
                                           1.0F);
            sp.origin.y = std::round(t * 2.0F);

            dp.smoke_emit_timer -= dt;
            if (dp.smoke_emit_timer <= 0.0F) {
                dp.smoke_emit_timer = 0.16F;
                emit_smoke_plume(pos, 1U, wope::Color{38U, 34U, 46U, 255U},
                                 wope::Color{88U, 84U, 98U, 255U},
                                 wope::Color{164U, 160U, 174U, 255U}, 1.50F, 2.25F, 4.0F);
            }

            if (dp.anim_timer >= dp.anim_duration) {
                dp.state = DestructibleState::Rubble;
                dp.anim_timer = 0.0F;
                dp.smoke_emit_timer = 0.30F;
                sp.source_rect = prop_source_rect(destructible_prop_sprite_index(dp.kind, 3U));
                sp.sort_layer = 3;
                sp.origin = {0.0F, 0.0F};
            }
            continue;
        }

        // DestructibleState::Rubble: smolder & emit lingering rising smoke plumes before clearing.
        dp.anim_timer += dt;
        dp.smoke_emit_timer -= dt;
        if (dp.smoke_emit_timer <= 0.0F && dp.anim_timer < dp.rubble_duration - 0.35F) {
            dp.smoke_emit_timer = (dp.kind == DestructiblePropKind::CursedBarrel ||
                                   dp.kind == DestructiblePropKind::TorchBrazier)
                                      ? 0.34F
                                      : 0.48F;
            wope::Color dark_c{42U, 38U, 48U, 255U};
            wope::Color mid_c{92U, 88U, 102U, 255U};
            wope::Color light_c{166U, 162U, 178U, 255U};
            if (dp.kind == DestructiblePropKind::CursedBarrel) {
                dark_c = wope::Color{30U, 24U, 30U, 255U};
                mid_c = wope::Color{82U, 66U, 72U, 255U};
                light_c = wope::Color{166U, 156U, 164U, 255U};
            } else if (dp.kind == DestructiblePropKind::BoneUrn) {
                dark_c = wope::Color{48U, 36U, 68U, 255U};
                mid_c = wope::Color{106U, 88U, 148U, 255U};
                light_c = wope::Color{188U, 178U, 214U, 255U};
            }
            emit_smoke_plume(pos, 1U, dark_c, mid_c, light_c, 1.50F, 2.20F, 3.6F);
        }

        // Brief pixel blink right before rubble fades away.
        const wope::f32 rem = dp.rubble_duration - dp.anim_timer;
        if (rem <= 0.35F) {
            sp.visible = ((state().tick_count / 3U) % 2U) == 0U;
        }
        if (dp.anim_timer >= dp.rubble_duration) {
            expired.push_back(e);
        }
    }

    for (auto e : expired) {
        if (reg_.valid(e)) {
            reg_.destroy(e);
        }
    }
}

void CrimsonSimulation::update_boss_danger_level(wope::f32 dt) {
    wope::f32 target = 0.0F;
    if (player_entity_ != entt::null && reg_.valid(player_entity_)) {
        const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
        const wope::Vec2 pc = entity_center(ptf);
        auto eview = reg_.view<const EnemyComponent, const wope::components::TransformComponent>();
        for (auto e : eview) {
            const auto& ec = eview.get<const EnemyComponent>(e);
            if (!ec.is_boss) {
                continue;
            }
            const auto& etf = eview.get<const wope::components::TransformComponent>(e);
            const wope::Vec2 ep = entity_center(etf, 16.0F);
            const wope::f32 dist = std::hypot(ep.x - pc.x, ep.y - pc.y);
            // Smooth proximity ramp when a MiniBoss or FinalBoss closes inside 150px.
            wope::f32 proximity = std::clamp((150.0F - dist) / 110.0F, 0.0F, 1.0F);
            if (ec.kind == EnemyKind::FinalBoss && reg_.all_of<BossComponent>(e)) {
                const auto& boss = reg_.get<BossComponent>(e);
                if (boss.attack_state == 1U || boss.attack_state == 2U) {
                    proximity = std::min(1.0F, proximity + 0.35F);
                }
            }
            target = std::max(target, proximity);
        }
    }
    auto& gs = state();
    const wope::f32 blend = std::clamp(dt * 8.0F, 0.0F, 1.0F);
    gs.boss_danger_level += (target - gs.boss_danger_level) * blend;
    if (gs.boss_danger_level < 0.005F && target <= 0.0F) {
        gs.boss_danger_level = 0.0F;
    }
}

void CrimsonSimulation::update_vfx(wope::f32 dt) {
    particles_.update(dt, 4.5F);
    update_destructibles(dt);
    floating_text_.update(dt, 3.0F);

    for (auto& fx : slash_fx_) {
        fx.life -= dt;
    }
    std::erase_if(slash_fx_, [](const SlashArcFx& f) { return f.life <= 0.0F; });

    for (auto& fx : lightning_fx_) {
        fx.life -= dt;
    }
    std::erase_if(lightning_fx_, [](const LightningBoltFx& f) { return f.life <= 0.0F; });

    for (auto& fx : pulse_rings_) {
        fx.life -= dt;
    }
    std::erase_if(pulse_rings_, [](const PulseRingFx& f) { return f.life <= 0.0F; });

    for (auto& fx : dash_telegraphs_) {
        fx.life -= dt;
    }
    std::erase_if(dash_telegraphs_, [](const BossDashTelegraphFx& f) { return f.life <= 0.0F; });

    for (auto& fx : explosions_) {
        fx.life -= dt;
        fx.spin += dt * 3.8F;
    }
    std::erase_if(explosions_, [](const FireballExplosionFx& f) { return f.life <= 0.0F; });

    for (auto& fx : radial_bursts_) {
        fx.life -= dt;
    }
    std::erase_if(radial_bursts_, [](const RadialBurstFx& f) { return f.life <= 0.0F; });

    for (auto& fx : impact_flashes_) {
        fx.life -= dt;
    }
    std::erase_if(impact_flashes_, [](const ImpactFlashFx& f) { return f.life <= 0.0F; });

    for (auto& puff : smoke_puffs_) {
        puff.age += dt;
        const wope::f32 sway = std::cos(puff.age * 2.8F + puff.sway_phase) * puff.sway_amp;
        puff.pos.x += (puff.vel.x + sway) * dt;
        puff.pos.y += puff.vel.y * dt;
        puff.vel.x *= std::max(0.0F, 1.0F - 1.2F * dt);
    }
    std::erase_if(smoke_puffs_, [](const SmokePuffFx& p) { return p.age >= p.max_life; });
}

void CrimsonSimulation::emit_burst_particles(wope::Vec2 pos, wope::Color color, wope::u32 count,
                                             wope::f32 speed_min, wope::f32 speed_max,
                                             wope::f32 life) {
    for (wope::u32 i = 0U; i < count; ++i) {
        const wope::f32 ang = rng_.next_unit_f32() * wope::kTwoPi;
        const wope::f32 spd = speed_min + rng_.next_unit_f32() * (speed_max - speed_min);
        particles_.emit(wope::fx::Particle{
            .pos = pos,
            .vel = {std::cos(ang) * spd, std::sin(ang) * spd},
            .color = color,
            .life = life * (0.75F + rng_.next_unit_f32() * 0.5F),
            .size = static_cast<wope::u8>((i % 3U == 0U) ? 2U : 1U),
        });
    }
}

void CrimsonSimulation::emit_smoke_plume(wope::Vec2 pos, wope::u32 count, wope::Color dark_col,
                                         wope::Color mid_col, wope::Color light_col,
                                         wope::f32 life_min, wope::f32 life_max, wope::f32 radius) {
    constexpr wope::usize kMaxSmokePuffs = 180U;
    for (wope::u32 i = 0U; i < count; ++i) {
        if (smoke_puffs_.size() >= kMaxSmokePuffs) {
            smoke_puffs_.erase(smoke_puffs_.begin());
        }
        const wope::f32 ox = (rng_.next_unit_f32() - 0.5F) * 10.0F;
        const wope::f32 oy = (rng_.next_unit_f32() - 0.5F) * 6.0F;
        const wope::f32 vx = (rng_.next_unit_f32() - 0.5F) * 8.0F;
        const wope::f32 vy = -(9.0F + rng_.next_unit_f32() * 8.0F);
        const wope::f32 life = life_min + rng_.next_unit_f32() * std::max(0.05F, life_max - life_min);
        smoke_puffs_.push_back(SmokePuffFx{
            .pos = {pos.x + ox, pos.y + oy},
            .vel = {vx, vy},
            .age = 0.0F,
            .max_life = life,
            .sway_phase = rng_.next_unit_f32() * wope::kTwoPi,
            .sway_amp = 2.5F + rng_.next_unit_f32() * 3.0F,
            .radius = radius * (0.85F + rng_.next_unit_f32() * 0.35F),
            .dark_color = dark_col,
            .mid_color = mid_col,
            .light_color = light_col,
            .flip_x = (rng_.next_range(2U) != 0U),
        });
    }
}

void CrimsonSimulation::emit_impact_flash(wope::Vec2 pos, wope::Color color, wope::f32 radius) {
    constexpr wope::usize kMaxImpactFlashes = 48U;
    if (impact_flashes_.size() >= kMaxImpactFlashes) {
        impact_flashes_.erase(impact_flashes_.begin());
    }
    impact_flashes_.push_back(ImpactFlashFx{
        .pos = pos,
        .color = color,
        .radius = radius,
        .life = 0.095F,
        .max_life = 0.095F,
        .seed = rng_.next_u32(),
    });
}

void CrimsonSimulation::trigger_speedlines(wope::f32 duration, wope::f32 intensity,
                                           wope::Color color) {
    auto& gs = state();
    const wope::f32 clamped_i = std::clamp(intensity, 0.0F, 1.0F);
    if (duration <= 0.0F || clamped_i <= 0.0F) {
        return;
    }
    if (gs.speedlines_timer <= 0.0F || clamped_i >= gs.speedlines_intensity) {
        gs.speedlines_timer = std::max(gs.speedlines_timer, duration);
        gs.speedlines_max_timer = std::max(duration, 0.10F);
        gs.speedlines_intensity = clamped_i;
        gs.speedlines_color = color;
    }
}

void CrimsonSimulation::push_damage_number(wope::Vec2 pos, wope::i32 value, wope::Color color,
                                           bool is_crit, bool is_heal) {
    char buf[16]{};
    if (is_heal) {
        std::snprintf(buf, sizeof(buf), "+%d", value);
    } else if (is_crit) {
        std::snprintf(buf, sizeof(buf), "%d!", value);
    } else {
        std::snprintf(buf, sizeof(buf), "%d", value);
    }
    floating_text_.emit(wope::fx::FloatingText{
        .pos = pos,
        .vel = {(rng_.next_unit_f32() - 0.5F) * 14.0F, is_crit ? -34.0F : -24.0F},
        .text = buf,
        .color = color,
        .life = is_crit ? 0.68F : 0.50F,
        .scale = 1,
    });
}

void CrimsonSimulation::emit_sfx(SfxKind kind, wope::f32 pitch_scale) {
    events_.enqueue<SfxEvent>(SfxEvent{.kind = kind, .pitch_scale = pitch_scale});
}

std::vector<OrbitalVisualSnapshot> CrimsonSimulation::active_orbitals() const {
    std::vector<OrbitalVisualSnapshot> out{};
    if (player_entity_ == entt::null || !reg_.valid(player_entity_)) {
        return out;
    }
    const auto& inv = inventory();
    const wope::u8 lv = inv.weapon_levels[static_cast<wope::usize>(WeaponType::OrbitalBible)];
    if (lv == 0U) {
        return out;
    }
    const bool evolved = lv >= kEvolvedWeaponLevel;
    if (!evolved && inv.orbital_active_timer <= 0.0F) {
        return out;
    }
    const ComputedPlayerStats stats = compute_player_stats();
    const wope::u32 count =
        (evolved ? 5U : (1U + (lv >= 2U ? 1U : 0U) + (lv >= 3U ? 1U : 0U) + (lv >= 5U ? 1U : 0U))) +
        stats.bonus_amount;
    const wope::f32 orbit_r =
        evolved ? 52.0F : (36.0F + 3.0F * static_cast<wope::f32>(lv - 1U));
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    const wope::Vec2 pc = entity_center(ptf);

    out.reserve(count);
    for (wope::u32 i = 0U; i < count; ++i) {
        const wope::f32 ang =
            inv.orbital_angle + static_cast<wope::f32>(i) * (wope::kTwoPi / static_cast<wope::f32>(count));
        out.push_back(OrbitalVisualSnapshot{
            .pos = {pc.x + std::cos(ang) * orbit_r, pc.y + std::sin(ang) * orbit_r},
            .evolved = evolved,
        });
    }
    return out;
}

GarlicVisualSnapshot CrimsonSimulation::active_garlic_aura() const noexcept {
    GarlicVisualSnapshot snap{};
    if (player_entity_ == entt::null || !reg_.valid(player_entity_)) {
        return snap;
    }
    const auto& inv = inventory();
    const wope::u8 lv = inv.weapon_levels[static_cast<wope::usize>(WeaponType::Garlic)];
    if (lv == 0U) {
        return snap;
    }
    const bool evolved = lv >= kEvolvedWeaponLevel;
    const auto& ptf = reg_.get<wope::components::TransformComponent>(player_entity_);
    snap.center = entity_center(ptf);
    snap.radius = evolved ? 62.0F : (32.0F + 5.5F * static_cast<wope::f32>(lv - 1U));
    snap.evolved = evolved;
    snap.active = true;
    return snap;
}

BossHudSnapshot CrimsonSimulation::boss_hud() const noexcept {
    BossHudSnapshot out{};
    const auto& gs = state();
    if (gs.final_boss_entity != entt::null && reg_.valid(gs.final_boss_entity) &&
        reg_.all_of<EnemyComponent>(gs.final_boss_entity)) {
        const auto& ec = reg_.get<EnemyComponent>(gs.final_boss_entity);
        out.active = true;
        out.is_final_boss = true;
        out.hp = ec.hp;
        out.max_hp = ec.max_hp;
        out.phase = reg_.all_of<BossComponent>(gs.final_boss_entity)
                        ? reg_.get<BossComponent>(gs.final_boss_entity).phase
                        : 1U;
        return out;
    }
    // Also show a boss bar while the Blood Warden mini-boss is alive!
    auto view = reg_.view<const EnemyComponent>();
    for (auto e : view) {
        const auto& ec = view.get<const EnemyComponent>(e);
        if (ec.kind == EnemyKind::MiniBoss) {
            out.active = true;
            out.is_final_boss = false;
            out.hp = ec.hp;
            out.max_hp = ec.max_hp;
            out.phase = 1U;
            return out;
        }
    }
    return out;
}

wope::u32 CrimsonSimulation::active_enemy_count() const noexcept {
    wope::u32 count = 0U;
    auto view = reg_.view<const EnemyComponent>();
    for (auto e : view) {
        (void)e;
        ++count;
    }
    return count;
}

wope::u32 CrimsonSimulation::active_gem_count() const noexcept {
    wope::u32 count = 0U;
    auto view = reg_.view<const XpGemComponent>();
    for (auto e : view) {
        (void)e;
        ++count;
    }
    return count;
}

wope::u32 CrimsonSimulation::active_destructible_count() const noexcept {
    wope::u32 count = 0U;
    auto view = reg_.view<const DestructiblePropComponent>();
    for (auto e : view) {
        const auto& dp = view.get<const DestructiblePropComponent>(e);
        if (dp.state == DestructibleState::Intact || dp.state == DestructibleState::Damaged) {
            ++count;
        }
    }
    return count;
}

wope::f32 CrimsonSimulation::compute_danger_vignette_intensity() const noexcept {
    if (state_entity_ == entt::null || !reg_.valid(state_entity_) ||
        player_entity_ == entt::null || !reg_.valid(player_entity_)) {
        return 0.0F;
    }
    const auto& gs = state();
    if (gs.phase != GamePhase::Playing) {
        return 0.0F;
    }
    const auto& p = player();
    const wope::f32 hp_ratio = std::clamp(p.hp / std::max(1.0F, p.max_hp), 0.0F, 1.0F);
    const wope::f32 low_hp_danger =
        (hp_ratio < 0.38F) ? std::clamp((0.38F - hp_ratio) / 0.38F, 0.0F, 1.0F) : 0.0F;
    const wope::f32 hurt_danger = (p.hit_flash_timer > 0.0F) ? 0.55F : 0.0F;
    const wope::f32 boss_danger = std::clamp(gs.boss_danger_level * 0.85F, 0.0F, 0.85F);
    return std::clamp(std::max({low_hp_danger, hurt_danger, boss_danger}), 0.0F, 1.0F);
}

SpeedlinesSnapshot CrimsonSimulation::compute_speedlines_state() const noexcept {
    SpeedlinesSnapshot out{};
    if (state_entity_ == entt::null || !reg_.valid(state_entity_) ||
        player_entity_ == entt::null || !reg_.valid(player_entity_)) {
        return out;
    }
    const auto& gs = state();
    if (gs.phase != GamePhase::Playing && gs.phase != GamePhase::LevelUp) {
        return out;
    }
    const auto& p = player();

    // 1. Timed burst speedlines (dash launch, level-up, evolution, magnet surge, rosary, boss dash).
    if (gs.speedlines_timer > 0.0F) {
        const wope::f32 decay =
            std::clamp(gs.speedlines_timer / std::max(0.05F, gs.speedlines_max_timer), 0.0F, 1.0F);
        out.intensity = std::clamp(gs.speedlines_intensity * (0.35F + 0.65F * decay), 0.0F, 1.0F);
        out.color = gs.speedlines_color;
    }

    // 2. Sustained player dash speedlines.
    if (gs.phase == GamePhase::Playing && p.dash_timer > 0.0F) {
        const wope::f32 dash_i = 0.72F;
        if (dash_i > out.intensity) {
            out.intensity = dash_i;
            out.color = hero_spec(p.hero).accent_color;
        }
    }

    // 3. Subtle sprint speedlines when moving fast with Swift Boots Lv 2+.
    if (gs.phase == GamePhase::Playing && p.is_moving) {
        const wope::u8 boots =
            inventory().passive_levels[static_cast<wope::usize>(PassiveType::SwiftBoots)];
        if (boots >= 2U) {
            const wope::f32 sprint_i = (boots >= 3U) ? 0.30F : 0.18F;
            if (sprint_i > out.intensity) {
                out.intensity = sprint_i;
                out.color = wope::Color{178U, 238U, 214U, 255U};
            }
        }
    }

    return out;
}

const GameStateComponent& CrimsonSimulation::state() const {
    return reg_.get<GameStateComponent>(state_entity_);
}

GameStateComponent& CrimsonSimulation::state() {
    return reg_.get<GameStateComponent>(state_entity_);
}

const PlayerComponent& CrimsonSimulation::player() const {
    return reg_.get<PlayerComponent>(player_entity_);
}

PlayerComponent& CrimsonSimulation::player() {
    return reg_.get<PlayerComponent>(player_entity_);
}

const WeaponInventoryComponent& CrimsonSimulation::inventory() const {
    return reg_.get<WeaponInventoryComponent>(player_entity_);
}

WeaponInventoryComponent& CrimsonSimulation::inventory() {
    return reg_.get<WeaponInventoryComponent>(player_entity_);
}

}  // namespace crimson_survivor
