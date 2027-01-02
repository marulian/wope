#include <cmath>
#include <cstdio>
#include <vector>

#include "fpc_art.hpp"
#include "fpc_audio.hpp"
#include "fpc_components.hpp"
#include "fpc_levels.hpp"
#include "fpc_simulation.hpp"
#include "fpc_types.hpp"

namespace {

using namespace florida_phone_call;

[[nodiscard]] bool is_strict_opaque_rgba(const std::vector<wope::u8>& px,
                                         wope::usize expected_bytes) {
    if (px.size() != expected_bytes) {
        return false;
    }
    for (wope::usize i = 3U; i < px.size(); i += 4U) {
        if (px[i] != 255U) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool is_strict_cutout_rgba(const std::vector<wope::u8>& px,
                                         wope::usize expected_bytes) {
    if (px.size() != expected_bytes) {
        return false;
    }
    bool has_transparent = false;
    bool has_opaque = false;
    for (wope::usize i = 3U; i < px.size(); i += 4U) {
        if (px[i] == 0U) {
            has_transparent = true;
        } else if (px[i] == 255U) {
            has_opaque = true;
        } else {
            return false;
        }
    }
    return has_transparent && has_opaque;
}

/// Clears all existing enemies and doors so isolated weapon tests cannot be interrupted.
void clear_enemies_and_doors(FpcSimulation& sim) {
    auto& reg = sim.registry();
    std::vector<entt::entity> doomed{};
    for (auto e : reg.view<EnemyAIComponent>()) {
        doomed.push_back(e);
    }
    for (auto e : reg.view<DoorEntityComponent>()) {
        doomed.push_back(e);
    }
    for (auto e : reg.view<GroundWeaponComponent>()) {
        doomed.push_back(e);
    }
    for (auto e : doomed) {
        if (reg.valid(e)) {
            reg.destroy(e);
        }
    }
}

/// Carves a clean walkable FloorConcrete rectangle inside the active level (preserving outer walls).
void carve_test_arena(LevelGrid& lvl, wope::i32 x0, wope::i32 y0, wope::i32 x1, wope::i32 y1) {
    for (wope::i32 y = y0; y <= y1; ++y) {
        for (wope::i32 x = x0; x <= x1; ++x) {
            if (x > 0 && y > 0 && x < static_cast<wope::i32>(lvl.width_tiles) - 1 &&
                y < static_cast<wope::i32>(lvl.height_tiles) - 1) {
                lvl.set_tile(x, y, TileType::FloorConcrete);
            }
        }
    }
}

void teleport_player(FpcSimulation& sim, wope::Vec2 pos, wope::Vec2 aim_dir = {1.0F, 0.0F}) {
    auto& reg = sim.registry();
    const auto player = sim.player_entity();
    auto& p = reg.get<PositionComponent>(player);
    p.pos = pos;
    p.prev_pos = pos;
    if (auto* vel = reg.try_get<VelocityComponent>(player); vel != nullptr) {
        vel->vel = {0.0F, 0.0F};
        vel->knockback_vel = {0.0F, 0.0F};
    }
    if (auto* aim = reg.try_get<AimDirectionComponent>(player); aim != nullptr) {
        aim->dir = wope::normalized_or(aim_dir, {1.0F, 0.0F});
        aim->angle_rad = std::atan2(aim->dir.y, aim->dir.x);
    }
}

int test_levels_and_spatial() {
    if (level_count() != kLevelCount) {
        std::fprintf(stderr, "Expected %u levels, got %u\n", kLevelCount, level_count());
        return 10;
    }

    for (wope::u32 idx = 0U; idx < kLevelCount; ++idx) {
        const LevelMetadata& meta = level_metadata(idx);
        if (meta.level_index != idx || meta.code_name.empty() || meta.address.empty() ||
            meta.caller_name.empty() || meta.briefing_line1.empty()) {
            std::fprintf(stderr, "Level %u metadata incomplete\n", idx);
            return 11;
        }
        if ((idx == 3U) != meta.is_boss_level) {
            std::fprintf(stderr, "Level %u is_boss_level mismatch\n", idx);
            return 12;
        }

        const LevelGrid lvl = build_level(idx);
        if (lvl.width_tiles < 10U || lvl.height_tiles < 10U || lvl.width_tiles > kMaxLevelCols ||
            lvl.height_tiles > kMaxLevelRows ||
            lvl.tiles.size() !=
                static_cast<wope::usize>(lvl.width_tiles) * static_cast<wope::usize>(lvl.height_tiles)) {
            std::fprintf(stderr, "Level %u has invalid grid dimensions (%ux%u)\n", idx,
                         lvl.width_tiles, lvl.height_tiles);
            return 13;
        }

        // Verify solid outer perimeter walls.
        const auto w = static_cast<wope::i32>(lvl.width_tiles);
        const auto h = static_cast<wope::i32>(lvl.height_tiles);
        for (wope::i32 x = 0; x < w; ++x) {
            if (!lvl.is_tile_solid_for_movement(x, 0) ||
                !lvl.is_tile_solid_for_movement(x, h - 1)) {
                std::fprintf(stderr, "Level %u top/bottom perimeter leak at x=%d\n", idx, x);
                return 14;
            }
        }
        for (wope::i32 y = 0; y < h; ++y) {
            if (!lvl.is_tile_solid_for_movement(0, y) ||
                !lvl.is_tile_solid_for_movement(w - 1, y)) {
                std::fprintf(stderr, "Level %u left/right perimeter leak at y=%d\n", idx, y);
                return 15;
            }
        }

        // Verify player spawn is in-bounds and walkable.
        const wope::i32 ptx = lvl.world_to_tile_x(lvl.player_spawn.x);
        const wope::i32 pty = lvl.world_to_tile_y(lvl.player_spawn.y);
        if (!lvl.in_bounds(ptx, pty) || lvl.is_tile_solid_for_movement(ptx, pty)) {
            std::fprintf(stderr, "Level %u player spawn (%d,%d) invalid or solid\n", idx, ptx, pty);
            return 16;
        }

        // Verify exit zone exists and is in-bounds.
        if (lvl.exit_zone_rect.w <= 0.0F || lvl.exit_zone_rect.h <= 0.0F) {
            std::fprintf(stderr, "Level %u missing exit_zone_rect\n", idx);
            return 17;
        }
        const wope::Vec2 exit_center{lvl.exit_zone_rect.x + lvl.exit_zone_rect.w * 0.5F,
                                     lvl.exit_zone_rect.y + lvl.exit_zone_rect.h * 0.5F};
        if (!lvl.in_bounds(lvl.world_to_tile_x(exit_center.x),
                           lvl.world_to_tile_y(exit_center.y))) {
            std::fprintf(stderr, "Level %u exit zone out of bounds\n", idx);
            return 18;
        }

        if (lvl.enemies.empty() || lvl.pickups.empty()) {
            std::fprintf(stderr, "Level %u missing enemies (%zu) or pickups (%zu)\n", idx,
                         lvl.enemies.size(), lvl.pickups.size());
            return 19;
        }

        bool found_boss = false;
        for (const auto& es : lvl.enemies) {
            if (!lvl.in_bounds(es.tile_x, es.tile_y) ||
                lvl.is_tile_solid_for_movement(es.tile_x, es.tile_y)) {
                std::fprintf(stderr, "Level %u enemy spawn (%d,%d) invalid or solid\n", idx,
                             es.tile_x, es.tile_y);
                return 20;
            }
            if (es.archetype == EnemyArchetype::RocketBoss) {
                found_boss = true;
            }
        }
        for (const auto& ps : lvl.pickups) {
            if (!lvl.in_bounds(ps.tile_x, ps.tile_y) ||
                lvl.is_tile_solid_for_movement(ps.tile_x, ps.tile_y)) {
                std::fprintf(stderr, "Level %u pickup spawn (%d,%d) invalid or solid\n", idx,
                             ps.tile_x, ps.tile_y);
                return 21;
            }
        }
        if (idx == 3U && (!found_boss || lvl.pickups.size() < 3U)) {
            std::fprintf(stderr, "Level 3 boss level missing RocketBoss or sufficient pickups\n");
            return 22;
        }
    }

    // Controlled spatial query verification (Vision vs Bullet vs Movement channels + glass shatter).
    LevelGrid synth = build_level(0U);
    carve_test_arena(synth, 2, 2, 10, 8);
    synth.set_tile(6, 5, TileType::GlassWindow);
    synth.set_tile(6, 3, TileType::LowCover);
    synth.set_tile(6, 7, TileType::WallInterior);

    const wope::Vec2 left_glass = synth.tile_center(3, 5);
    const wope::Vec2 right_glass = synth.tile_center(9, 5);
    if (!has_line_of_sight(synth, left_glass, right_glass)) {
        std::fprintf(stderr, "GlassWindow must NOT block Vision line-of-sight\n");
        return 23;
    }
    const auto bullet_glass_hit =
        raycast_level(synth, left_glass, {1.0F, 0.0F}, 120.0F, RaycastChannel::Bullet);
    if (!bullet_glass_hit.hit || bullet_glass_hit.tile_x != 6 || bullet_glass_hit.tile_y != 5 ||
        bullet_glass_hit.tile != TileType::GlassWindow) {
        std::fprintf(stderr, "Bullet raycast failed to hit GlassWindow at (6,5)\n");
        return 24;
    }
    if (!synth.shatter_glass_at(6, 5) || synth.tile_at(6, 5) != TileType::GlassShattered) {
        std::fprintf(stderr, "shatter_glass_at failed to convert GlassWindow to GlassShattered\n");
        return 25;
    }
    const auto bullet_after_shatter =
        raycast_level(synth, left_glass, {1.0F, 0.0F}, 96.0F, RaycastChannel::Bullet);
    if (bullet_after_shatter.hit) {
        std::fprintf(stderr, "Bullet raycast should pass through GlassShattered\n");
        return 26;
    }

    // LowCover blocks Movement but NOT Bullet or Vision.
    const wope::Vec2 left_cover = synth.tile_center(3, 3);
    const wope::Vec2 right_cover = synth.tile_center(9, 3);
    if (!has_line_of_sight(synth, left_cover, right_cover)) {
        std::fprintf(stderr, "LowCover must NOT block Vision\n");
        return 27;
    }
    if (raycast_level(synth, left_cover, {1.0F, 0.0F}, 96.0F, RaycastChannel::Bullet).hit) {
        std::fprintf(stderr, "LowCover must NOT block Bullets\n");
        return 28;
    }
    if (!raycast_level(synth, left_cover, {1.0F, 0.0F}, 96.0F, RaycastChannel::Movement).hit) {
        std::fprintf(stderr, "LowCover MUST block Movement\n");
        return 29;
    }

    // WallInterior blocks Vision.
    if (has_line_of_sight(synth, synth.tile_center(3, 7), synth.tile_center(9, 7))) {
        std::fprintf(stderr, "WallInterior MUST block Vision\n");
        return 30;
    }

    // Circle vs solid wall resolution.
    bool hit_wall = false;
    wope::Vec2 normal{0.0F, 0.0F};
    const wope::Vec2 wall_center = synth.tile_center(6, 7);
    const wope::Vec2 overlapping{wall_center.x - (kTileSizeF * 0.5F) - 1.0F, wall_center.y};
    const wope::Vec2 resolved =
        resolve_circle_against_level(synth, overlapping, kPlayerRadius, &hit_wall, &normal);
    if (!hit_wall || resolved.x >= overlapping.x || wope::length_sq(normal) < 0.5F) {
        std::fprintf(stderr, "resolve_circle_against_level failed to push circle out of wall\n");
        return 31;
    }

    return 0;
}

int test_state_machine_and_restart() {
    FpcSimulation sim{0x12345678ULL};
    if (sim.game_state() != GameState::Title) {
        std::fprintf(stderr, "Initial state should be Title\n");
        return 40;
    }

    sim.start_new_game(0x12345678ULL);
    if (sim.game_state() != GameState::PhoneBriefing || sim.current_level_index() != 0U) {
        std::fprintf(stderr, "start_new_game should enter PhoneBriefing on level 0\n");
        return 41;
    }

    FpcInputState confirm{};
    confirm.confirm_pressed = true;
    sim.step(confirm, kFixedDt);
    if (sim.game_state() != GameState::Playing || sim.player_entity() == entt::null) {
        std::fprintf(stderr, "Confirm from PhoneBriefing should enter Playing with valid player\n");
        return 42;
    }

    const wope::u32 initial_enemies = sim.alive_enemy_count();
    if (initial_enemies == 0U) {
        std::fprintf(stderr, "Level 0 should have live enemies\n");
        return 43;
    }

    // Pause and resume.
    sim.toggle_pause();
    if (sim.game_state() != GameState::Paused) {
        std::fprintf(stderr, "toggle_pause did not pause\n");
        return 44;
    }
    const wope::u32 ticks_before_pause = sim.tick_count();
    sim.step(FpcInputState{}, kFixedDt);
    if (sim.tick_count() != ticks_before_pause) {
        std::fprintf(stderr, "Paused simulation should not advance gameplay ticks\n");
        return 45;
    }
    sim.toggle_pause();
    if (sim.game_state() != GameState::Playing) {
        std::fprintf(stderr, "toggle_pause did not resume Playing\n");
        return 46;
    }

    // Damage player and modify world, then trigger instant R restart.
    sim.spawn_decal(sim.level().player_spawn, DecalKind::BloodPool);
    sim.damage_actor(sim.player_entity(), 150.0F, WeaponType::Pistol, {0.0F, 0.0F},
                     sim.level().player_spawn);
    sim.step(FpcInputState{}, kFixedDt);
    if (sim.game_state() != GameState::Dead) {
        std::fprintf(stderr, "Lethal player damage should transition to Dead\n");
        return 47;
    }

    FpcInputState restart_in{};
    restart_in.restart_pressed = true;
    sim.step(restart_in, kFixedDt);
    if (sim.game_state() != GameState::Playing || sim.alive_enemy_count() != initial_enemies) {
        std::fprintf(stderr, "Instant R restart failed to reset level cleanly\n");
        return 48;
    }
    const auto& hp = sim.registry().get<HealthComponent>(sim.player_entity());
    if (!hp.alive || hp.hp < kPlayerMaxHp * 0.99F) {
        std::fprintf(stderr, "Restarted player should be alive at full HP\n");
        return 49;
    }

    sim.return_to_title();
    if (sim.game_state() != GameState::Title) {
        std::fprintf(stderr, "return_to_title failed\n");
        return 50;
    }
    return 0;
}

int test_bat_glass_and_doors() {
    FpcSimulation sim{0xBA70001ULL};
    sim.load_level(0U, false);
    clear_enemies_and_doors(sim);
    carve_test_arena(sim.level_mut(), 2, 2, 11, 8);

    struct EventCounters {
        wope::u32 kills{0U};
        wope::u32 glass{0U};
        wope::u32 doors{0U};
        void on_kill(const EnemyKilledEvent&) { ++kills; }
        void on_glass(const GlassShatteredEvent&) { ++glass; }
        void on_door(const DoorKickedEvent&) { ++doors; }
    } counters{};

    sim.events().dispatcher().sink<EnemyKilledEvent>().connect<&EventCounters::on_kill>(counters);
    sim.events().dispatcher().sink<GlassShatteredEvent>().connect<&EventCounters::on_glass>(
        counters);
    sim.events().dispatcher().sink<DoorKickedEvent>().connect<&EventCounters::on_door>(counters);

    // Place open floor at (6,5) for thug, GlassWindow at (5,4), and closed door at (6,6).
    sim.level_mut().set_tile(5, 4, TileType::GlassWindow);
    sim.level_mut().set_tile(6, 6, TileType::DoorFrame);
    const auto door = sim.spawn_door(DoorSpawnSpec{.tile_x = 6, .tile_y = 6, .horizontal = false});

    const wope::Vec2 player_pos = sim.level().tile_center(5, 5);
    teleport_player(sim, player_pos, {1.0F, 0.0F});
    sim.give_player_weapon(WeaponType::Bat);

    const auto thug = sim.spawn_enemy(EnemySpawnSpec{
        .tile_x = 6,
        .tile_y = 5,
        .archetype = EnemyArchetype::BatThug,
        .weapon = WeaponType::Bat,
    });
    // Put thug right inside bat reach (14 px to the right of player) on open floor.
    sim.registry().get<PositionComponent>(thug).pos = {player_pos.x + 14.0F, player_pos.y};

    FpcInputState swing{};
    swing.aim_dir = {1.0F, 0.0F};
    swing.attack_pressed = true;
    swing.attack_held = true;
    sim.step(swing, kFixedDt);
    for (int i = 0; i < 22; ++i) {
        sim.step(FpcInputState{.aim_dir = {1.0F, 0.0F}}, kFixedDt);
    }

    if (counters.kills == 0U) {
        std::fprintf(stderr, "Bat swing failed to kill nearby BatThug\n");
        return 60;
    }

    // Swing upward at GlassWindow (5,4) after bat cooldown expires.
    FpcInputState glass_swing{};
    glass_swing.aim_dir = {0.0F, -1.0F};
    glass_swing.attack_pressed = true;
    glass_swing.attack_held = true;
    sim.step(glass_swing, kFixedDt);
    for (int i = 0; i < 6; ++i) {
        sim.step(FpcInputState{.aim_dir = {0.0F, -1.0F}}, kFixedDt);
    }
    if (counters.glass == 0U || sim.level().tile_at(5, 4) != TileType::GlassShattered) {
        std::fprintf(stderr, "Bat swing failed to shatter GlassWindow at (5,4)\n");
        return 61;
    }

    // Kick door directly and verify open state + DoorKickedEvent.
    sim.kick_door(door, {1.0F, 0.0F}, true);
    sim.step(FpcInputState{}, kFixedDt);
    const auto& dc = sim.registry().get<DoorEntityComponent>(door);
    if ((!dc.is_open && !dc.blown_off) || counters.doors == 0U) {
        std::fprintf(stderr, "kick_door failed to open door or emit DoorKickedEvent\n");
        return 62;
    }

    // Regression: pressing RMB/E (both interact_pressed & pickup_or_throw_pressed) in front of a
    // closed door while holding a weapon must kick the door WITHOUT throwing away the weapon.
    sim.level_mut().set_tile(6, 5, TileType::DoorFrame);
    const auto door2 = sim.spawn_door(DoorSpawnSpec{.tile_x = 6, .tile_y = 5, .horizontal = false});
    const wope::Vec2 before_door2 = sim.level().tile_center(5, 5);
    teleport_player(sim, before_door2, {1.0F, 0.0F});
    sim.give_player_weapon(WeaponType::Pistol, 9);
    const wope::u32 doors_before = counters.doors;
    FpcInputState kick_btn{};
    kick_btn.aim_dir = {1.0F, 0.0F};
    kick_btn.interact_pressed = true;
    kick_btn.pickup_or_throw_pressed = true;
    sim.step(kick_btn, kFixedDt);
    const auto& dc2 = sim.registry().get<DoorEntityComponent>(door2);
    const auto& pslot = sim.registry().get<WeaponSlotComponent>(sim.player_entity());
    if (!dc2.is_open || counters.doors <= doors_before || pslot.weapon != WeaponType::Pistol) {
        std::fprintf(stderr,
                     "Interact door kick threw equipped weapon or failed to kick door (open=%d, "
                     "weapon=%u)\n",
                     dc2.is_open ? 1 : 0, static_cast<unsigned>(pslot.weapon));
        return 63;
    }

    return 0;
}

int test_pistol_and_noise_alert() {
    FpcSimulation sim{0x915701ULL};
    sim.load_level(0U, false);
    clear_enemies_and_doors(sim);
    carve_test_arena(sim.level_mut(), 2, 2, 13, 9);

    struct ShotProbe {
        wope::u32 shots{0U};
        wope::u32 kills{0U};
        WeaponType last_weapon{WeaponType::Unarmed};
        void on_shot(const ShotFiredEvent& e) {
            ++shots;
            last_weapon = e.weapon;
        }
        void on_kill(const EnemyKilledEvent&) { ++kills; }
    } probe{};

    sim.events().dispatcher().sink<ShotFiredEvent>().connect<&ShotProbe::on_shot>(probe);
    sim.events().dispatcher().sink<EnemyKilledEvent>().connect<&ShotProbe::on_kill>(probe);

    const wope::Vec2 player_pos = sim.level().tile_center(4, 5);
    teleport_player(sim, player_pos, {1.0F, 0.0F});
    sim.give_player_weapon(WeaponType::Pistol, 12);

    // Target directly downrange.
    (void)sim.spawn_enemy(EnemySpawnSpec{
        .tile_x = 8,
        .tile_y = 5,
        .archetype = EnemyArchetype::PistolMobster,
        .weapon = WeaponType::Pistol,
        .facing_angle_rad = 0.0F,  // Facing away so he doesn't pre-aggro via vision
    });

    // Wall separator and bystander inside pistol noise_radius (185px), blocked from vision.
    sim.level_mut().set_tile(4, 3, TileType::WallInterior);
    sim.level_mut().set_tile(5, 3, TileType::WallInterior);
    sim.level_mut().set_tile(6, 3, TileType::WallInterior);
    const auto listener = sim.spawn_enemy(EnemySpawnSpec{
        .tile_x = 5,
        .tile_y = 2,
        .archetype = EnemyArchetype::BatThug,
        .weapon = WeaponType::Bat,
        .facing_angle_rad = -wope::kPi * 0.5F,
    });

    FpcInputState shoot{};
    shoot.aim_dir = {1.0F, 0.0F};
    shoot.attack_pressed = true;
    shoot.attack_held = true;
    sim.step(shoot, kFixedDt);

    const auto& slot = sim.registry().get<WeaponSlotComponent>(sim.player_entity());
    if (slot.ammo != 11 || probe.shots == 0U || probe.last_weapon != WeaponType::Pistol) {
        std::fprintf(stderr, "Pistol shot failed (ammo=%d, shots=%u)\n", slot.ammo, probe.shots);
        return 70;
    }

    for (int i = 0; i < 30; ++i) {
        sim.step(FpcInputState{.aim_dir = {1.0F, 0.0F}}, kFixedDt);
    }

    if (probe.kills == 0U) {
        std::fprintf(stderr, "Pistol projectile failed to kill target mobster\n");
        return 71;
    }
    if (sim.registry().valid(listener)) {
        const auto& ai = sim.registry().get<EnemyAIComponent>(listener);
        if (ai.state == EnemyAIState::Idle && !ai.has_heard_sound) {
            std::fprintf(stderr, "Nearby enemy was not alerted by pistol gunshot noise\n");
            return 72;
        }
    }

    return 0;
}

int test_shotgun_cone() {
    FpcSimulation sim{0x1260001ULL};
    sim.load_level(1U, false);
    clear_enemies_and_doors(sim);
    carve_test_arena(sim.level_mut(), 2, 2, 12, 8);

    const wope::Vec2 player_pos = sim.level().tile_center(4, 5);
    teleport_player(sim, player_pos, {1.0F, 0.0F});
    sim.give_player_weapon(WeaponType::Shotgun, 6);

    const auto enforcer = sim.spawn_enemy(EnemySpawnSpec{
        .tile_x = 7,
        .tile_y = 5,
        .archetype = EnemyArchetype::ShotgunEnforcer,
        .weapon = WeaponType::Shotgun,
        .facing_angle_rad = 0.0F,
    });
    sim.registry().get<PositionComponent>(enforcer).pos = {player_pos.x + 38.0F, player_pos.y};

    FpcInputState fire{};
    fire.aim_dir = {1.0F, 0.0F};
    fire.attack_pressed = true;
    fire.attack_held = true;
    sim.step(fire, kFixedDt);

    const auto& slot = sim.registry().get<WeaponSlotComponent>(sim.player_entity());
    if (slot.ammo != 5) {
        std::fprintf(stderr, "Shotgun should consume 1 shell (ammo=%d)\n", slot.ammo);
        return 80;
    }

    // Count pellets spawned or already impacting; check spread across multiple projectiles.
    wope::u32 pellet_count = 0U;
    bool distinct_angles = false;
    wope::f32 first_vy = 0.0F;
    auto pview = sim.registry().view<ProjectileComponent, VelocityComponent>();
    for (auto e : pview) {
        const auto& pc = pview.get<ProjectileComponent>(e);
        if (pc.source_weapon == WeaponType::Shotgun && pc.from_player) {
            const auto& vc = pview.get<VelocityComponent>(e);
            if (pellet_count == 0U) {
                first_vy = vc.vel.y;
            } else if (std::abs(vc.vel.y - first_vy) > 1.0F) {
                distinct_angles = true;
            }
            ++pellet_count;
        }
    }
    if (pellet_count < 4U || !distinct_angles) {
        std::fprintf(stderr, "Shotgun did not fire multi-pellet cone (pellets=%u)\n", pellet_count);
        return 81;
    }

    for (int i = 0; i < 20; ++i) {
        sim.step(FpcInputState{.aim_dir = {1.0F, 0.0F}}, kFixedDt);
    }

    const bool enforcer_dead = !sim.registry().valid(enforcer) ||
                               !sim.registry().get<HealthComponent>(enforcer).alive;
    if (!enforcer_dead) {
        std::fprintf(stderr, "Close-range shotgun blast failed to kill ShotgunEnforcer\n");
        return 82;
    }

    return 0;
}

int test_grenade_throw_bounce_and_blast() {
    FpcSimulation sim{0x68E4ADEULL};
    sim.load_level(0U, false);
    clear_enemies_and_doors(sim);
    carve_test_arena(sim.level_mut(), 2, 2, 12, 8);

    // Wall to bounce off at (9, 5) and glass window nearby at (8, 4).
    sim.level_mut().set_tile(9, 5, TileType::WallInterior);
    sim.level_mut().set_tile(8, 4, TileType::GlassWindow);

    struct BlastProbe {
        wope::u32 explosions{0U};
        wope::u32 glass{0U};
        bool saw_non_boss_blast{false};
        void on_exp(const ExplosionEvent& e) {
            ++explosions;
            if (!e.from_boss) {
                saw_non_boss_blast = true;
            }
        }
        void on_glass(const GlassShatteredEvent&) { ++glass; }
    } probe{};

    sim.events().dispatcher().sink<ExplosionEvent>().connect<&BlastProbe::on_exp>(probe);
    sim.events().dispatcher().sink<GlassShatteredEvent>().connect<&BlastProbe::on_glass>(probe);

    const wope::Vec2 player_pos = sim.level().tile_center(3, 5);
    teleport_player(sim, player_pos, {1.0F, 0.0F});
    sim.set_player_grenades(2);

    const auto target = sim.spawn_enemy(EnemySpawnSpec{
        .tile_x = 8,
        .tile_y = 5,
        .archetype = EnemyArchetype::PistolMobster,
        .weapon = WeaponType::Pistol,
        .facing_angle_rad = 0.0F,
    });

    FpcInputState throw_in{};
    throw_in.aim_dir = {1.0F, 0.0F};
    throw_in.grenade_pressed = true;
    sim.step(throw_in, kFixedDt);

    if (sim.hud_snapshot().grenades != 1) {
        std::fprintf(stderr, "Grenade throw did not decrement grenade count (got %d)\n",
                     sim.hud_snapshot().grenades);
        return 90;
    }

    wope::u32 grenade_entities = 0U;
    for (auto e : sim.registry().view<GrenadeEntityComponent>()) {
        (void)e;
        ++grenade_entities;
    }
    if (grenade_entities == 0U) {
        std::fprintf(stderr, "Grenade throw did not spawn GrenadeEntityComponent\n");
        return 91;
    }

    // Step until after fuse expires (1.35s + margin = 2.0s).
    for (int i = 0; i < 120; ++i) {
        sim.step(FpcInputState{.aim_dir = {1.0F, 0.0F}}, kFixedDt);
    }

    if (probe.explosions == 0U || !probe.saw_non_boss_blast) {
        std::fprintf(stderr, "Grenade failed to detonate and emit ExplosionEvent\n");
        return 92;
    }
    const bool target_dead =
        !sim.registry().valid(target) || !sim.registry().get<HealthComponent>(target).alive;
    if (!target_dead) {
        std::fprintf(stderr, "Grenade AoE blast failed to kill enemy in blast radius\n");
        return 93;
    }
    if (probe.glass == 0U || sim.level().tile_at(8, 4) != TileType::GlassShattered) {
        std::fprintf(stderr, "Grenade blast failed to shatter nearby GlassWindow\n");
        return 94;
    }

    return 0;
}

int test_pickup_swap_and_throw() {
    FpcSimulation sim{0x91C0B0BULL};
    sim.load_level(0U, false);
    clear_enemies_and_doors(sim);
    carve_test_arena(sim.level_mut(), 2, 2, 12, 8);

    const wope::Vec2 player_pos = sim.level().tile_center(4, 5);
    teleport_player(sim, player_pos, {1.0F, 0.0F});
    sim.give_player_weapon(WeaponType::Bat);

    // Spawn shotgun directly under player and pick up / swap.
    (void)sim.spawn_ground_weapon(player_pos, WeaponType::Shotgun, 6);

    FpcInputState pickup{};
    pickup.aim_dir = {1.0F, 0.0F};
    pickup.pickup_or_throw_pressed = true;
    sim.step(pickup, kFixedDt);

    const auto& slot_after_pickup = sim.registry().get<WeaponSlotComponent>(sim.player_entity());
    if (slot_after_pickup.weapon != WeaponType::Shotgun || slot_after_pickup.ammo != 6) {
        std::fprintf(stderr, "Weapon pickup failed to equip Shotgun (weapon=%u, ammo=%d)\n",
                     static_cast<unsigned>(slot_after_pickup.weapon), slot_after_pickup.ammo);
        return 100;
    }

    // Move away from dropped Bat, place enemy in front, and throw Shotgun at enemy.
    const wope::Vec2 throw_pos = sim.level().tile_center(6, 5);
    teleport_player(sim, throw_pos, {1.0F, 0.0F});
    const auto mobster = sim.spawn_enemy(EnemySpawnSpec{
        .tile_x = 8,
        .tile_y = 5,
        .archetype = EnemyArchetype::PistolMobster,
        .weapon = WeaponType::Pistol,
        .facing_angle_rad = 0.0F,
    });
    sim.registry().get<PositionComponent>(mobster).pos = {throw_pos.x + 36.0F, throw_pos.y};

    FpcInputState throw_wpn{};
    throw_wpn.aim_dir = {1.0F, 0.0F};
    throw_wpn.pickup_or_throw_pressed = true;
    sim.step(throw_wpn, kFixedDt);

    if (sim.registry().get<WeaponSlotComponent>(sim.player_entity()).weapon !=
        WeaponType::Unarmed) {
        std::fprintf(stderr, "Throwing weapon should leave player Unarmed\n");
        return 101;
    }

    bool saw_thrown = false;
    for (auto e : sim.registry().view<GroundWeaponComponent>()) {
        const auto& gw = sim.registry().get<GroundWeaponComponent>(e);
        if (gw.thrown_active && gw.weapon == WeaponType::Shotgun) {
            saw_thrown = true;
        }
    }
    if (!saw_thrown) {
        std::fprintf(stderr, "Throwing weapon did not spawn active thrown GroundWeaponComponent\n");
        return 102;
    }

    bool enemy_stunned_or_hit = false;
    for (int i = 0; i < 25; ++i) {
        sim.step(FpcInputState{.aim_dir = {1.0F, 0.0F}}, kFixedDt);
        if (!sim.registry().valid(mobster)) {
            enemy_stunned_or_hit = true;
            break;
        }
        const auto& ai = sim.registry().get<EnemyAIComponent>(mobster);
        const auto& hp = sim.registry().get<HealthComponent>(mobster);
        if (ai.state == EnemyAIState::Stunned || ai.stun_timer > 0.0F || !hp.alive ||
            hp.hp < hp.max_hp) {
            enemy_stunned_or_hit = true;
            break;
        }
    }
    if (!enemy_stunned_or_hit) {
        std::fprintf(stderr, "Thrown weapon did not stun or damage target enemy\n");
        return 103;
    }

    return 0;
}

int test_boss_fight_and_victory() {
    FpcSimulation sim{0xB055F164ULL};
    sim.load_level(3U, false);

    if (sim.boss_entity() == entt::null || !sim.registry().valid(sim.boss_entity())) {
        std::fprintf(stderr, "Level 3 (Boss) failed to spawn boss_entity\n");
        return 110;
    }
    const auto boss = sim.boss_entity();
    if (!sim.registry().all_of<BossAIComponent, HealthComponent, PositionComponent>(boss)) {
        std::fprintf(stderr, "Boss entity missing required components\n");
        return 111;
    }
    if (!sim.hud_snapshot().boss.active || sim.hud_snapshot().boss.phase != BossPhase::Phase1) {
        std::fprintf(stderr, "Boss HUD snapshot should be active in Phase1\n");
        return 112;
    }

    struct BossProbe {
        wope::u32 phase_events{0U};
        BossPhase last_phase{BossPhase::Phase1};
        wope::u32 boss_explosions{0U};
        wope::u32 level_clears{0U};
        void on_phase(const BossPhaseEvent& e) {
            ++phase_events;
            last_phase = e.new_phase;
        }
        void on_exp(const ExplosionEvent& e) {
            if (e.from_boss) {
                ++boss_explosions;
            }
        }
        void on_clear(const LevelClearedEvent&) { ++level_clears; }
    } probe{};

    sim.events().dispatcher().sink<BossPhaseEvent>().connect<&BossProbe::on_phase>(probe);
    sim.events().dispatcher().sink<ExplosionEvent>().connect<&BossProbe::on_exp>(probe);
    sim.events().dispatcher().sink<LevelClearedEvent>().connect<&BossProbe::on_clear>(probe);

    // Clear non-boss guards so we isolate the Boss AI rocket & phase state machine.
    {
        std::vector<entt::entity> guards{};
        for (auto e : sim.registry().view<EnemyAIComponent>()) {
            if (e != boss) {
                guards.push_back(e);
            }
        }
        for (auto e : guards) {
            sim.registry().destroy(e);
        }
    }

    // Place player within open sightline of boss, keep player invulnerable while observing rocket.
    const wope::Vec2 boss_pos = sim.registry().get<PositionComponent>(boss).pos;
    wope::Vec2 watch_pos = sim.level().player_spawn;
    const std::array<wope::Vec2, 8> dirs = {{{-1.0F, 0.0F},
                                             {1.0F, 0.0F},
                                             {0.0F, 1.0F},
                                             {0.0F, -1.0F},
                                             {-0.7071F, 0.7071F},
                                             {0.7071F, 0.7071F},
                                             {-0.7071F, -0.7071F},
                                             {0.7071F, -0.7071F}}};
    const std::array<wope::f32, 3> dists = {88.0F, 64.0F, 112.0F};
    bool found_vantage = false;
    for (wope::f32 dist : dists) {
        for (const auto d : dirs) {
            const wope::Vec2 candidate = boss_pos + d * dist;
            const wope::i32 tx = sim.level().world_to_tile_x(candidate.x);
            const wope::i32 ty = sim.level().world_to_tile_y(candidate.y);
            if (sim.level().in_bounds(tx, ty) &&
                !sim.level().is_tile_solid_for_movement(tx, ty) &&
                has_line_of_sight(sim.level(), candidate, boss_pos)) {
                watch_pos = candidate;
                found_vantage = true;
                break;
            }
        }
        if (found_vantage) {
            break;
        }
    }
    teleport_player(sim, watch_pos, wope::normalized_or(boss_pos - watch_pos));

    bool saw_boss_rocket = false;
    wope::f32 max_telegraph_charge = 0.0F;
    for (int i = 0; i < 240; ++i) {
        sim.registry().get<HealthComponent>(sim.player_entity()).invuln_timer = 1.0F;
        sim.step(FpcInputState{}, kFixedDt);
        for (const auto& tele : sim.rocket_telegraphs().items()) {
            max_telegraph_charge = std::max(max_telegraph_charge, tele.charge_progress);
        }
        for (auto e : sim.registry().view<RocketEntityComponent>()) {
            if (sim.registry().get<RocketEntityComponent>(e).from_boss) {
                saw_boss_rocket = true;
            }
        }
        if (saw_boss_rocket && probe.boss_explosions > 0U) {
            break;
        }
    }
    if (!saw_boss_rocket) {
        std::fprintf(stderr, "BossAISystem failed to fire a RocketEntityComponent within 4s\n");
        return 113;
    }
    if (max_telegraph_charge < 0.75F) {
        std::fprintf(stderr, "Boss rocket telegraph charge_progress stalled (max=%.3f)\n",
                     static_cast<double>(max_telegraph_charge));
        return 119;
    }
    // Step a bit longer if the rocket is still in flight so we verify splash detonation.
    for (int i = 0; i < 180 && probe.boss_explosions == 0U; ++i) {
        sim.registry().get<HealthComponent>(sim.player_entity()).invuln_timer = 1.0F;
        sim.step(FpcInputState{}, kFixedDt);
    }
    if (probe.boss_explosions == 0U) {
        std::fprintf(stderr, "Boss rocket failed to detonate with ExplosionEvent(from_boss=true)\n");
        return 114;
    }

    // Drive boss through Phase 2 (<66% HP) and Phase 3 (<33% HP).
    const wope::f32 max_hp = sim.registry().get<HealthComponent>(boss).max_hp;
    sim.damage_actor(boss, max_hp * 0.42F, WeaponType::Shotgun, {0.0F, 0.0F}, watch_pos);
    for (int i = 0; i < 4; ++i) {
        sim.registry().get<HealthComponent>(sim.player_entity()).invuln_timer = 1.0F;
        sim.step(FpcInputState{}, kFixedDt);
    }
    if (sim.registry().get<BossAIComponent>(boss).phase != BossPhase::Phase2 ||
        probe.phase_events < 1U) {
        std::fprintf(stderr, "Boss failed to transition to Phase2 (phase=%u, events=%u)\n",
                     static_cast<unsigned>(sim.registry().get<BossAIComponent>(boss).phase),
                     probe.phase_events);
        return 115;
    }

    sim.damage_actor(boss, max_hp * 0.35F, WeaponType::Grenade, {0.0F, 0.0F}, watch_pos);
    for (int i = 0; i < 4; ++i) {
        sim.registry().get<HealthComponent>(sim.player_entity()).invuln_timer = 1.0F;
        sim.step(FpcInputState{}, kFixedDt);
    }
    if (sim.registry().get<BossAIComponent>(boss).phase != BossPhase::Phase3 ||
        probe.phase_events < 2U) {
        std::fprintf(stderr, "Boss failed to transition to Phase3 (phase=%u, events=%u)\n",
                     static_cast<unsigned>(sim.registry().get<BossAIComponent>(boss).phase),
                     probe.phase_events);
        return 116;
    }

    // Finish off the boss (and any summoned Phase-3 backup thugs) and confirm Victory.
    sim.damage_actor(boss, max_hp * 2.0F, WeaponType::Grenade, {0.0F, 0.0F}, watch_pos);
    for (int i = 0; i < 6; ++i) {
        sim.registry().get<HealthComponent>(sim.player_entity()).invuln_timer = 1.0F;
        sim.step(FpcInputState{}, kFixedDt);
    }
    // Eliminate any Phase-3 summoned reinforcements if present.
    {
        std::vector<entt::entity> stragglers{};
        for (auto e : sim.registry().view<EnemyAIComponent, HealthComponent>()) {
            if (sim.registry().get<HealthComponent>(e).alive) {
                stragglers.push_back(e);
            }
        }
        for (auto e : stragglers) {
            sim.damage_actor(e, 500.0F, WeaponType::Shotgun, {0.0F, 0.0F}, watch_pos);
        }
        sim.step(FpcInputState{}, kFixedDt);
    }

    if (sim.alive_enemy_count() != 0U || !sim.stage_enemies_cleared()) {
        std::fprintf(stderr, "Defeating boss did not clear level 3 (alive=%u)\n",
                     sim.alive_enemy_count());
        return 117;
    }

    // Walk into exit zone (or advance from StageClear) to trigger Victory.
    if (sim.game_state() == GameState::Playing) {
        const auto& ez = sim.level().exit_zone_rect;
        teleport_player(sim, {ez.x + ez.w * 0.5F, ez.y + ez.h * 0.5F});
        for (int i = 0; i < 10 && sim.game_state() == GameState::Playing; ++i) {
            sim.step(FpcInputState{.interact_pressed = true, .confirm_pressed = true}, kFixedDt);
        }
    }
    if (sim.game_state() == GameState::StageClear) {
        sim.advance_to_next_level();
    }
    if (sim.game_state() != GameState::Victory) {
        std::fprintf(stderr, "Completing boss level should reach Victory (state=%u)\n",
                     static_cast<unsigned>(sim.game_state()));
        return 118;
    }

    return 0;
}

int test_progression_combo_and_rank() {
    // Rank helper checks.
    const LevelMetadata& m0 = level_metadata(0U);
    if (compute_stage_rank(0U, m0) != StageRank::C ||
        compute_stage_rank(m0.target_score_a, m0) != StageRank::A ||
        compute_stage_rank(m0.target_score_s, m0) != StageRank::S ||
        rank_label(StageRank::S) != "S") {
        std::fprintf(stderr, "StageRank computation failed\n");
        return 120;
    }

    FpcSimulation sim{0xC03B0123ULL};
    for (wope::u32 lvl_idx = 0U; lvl_idx < 3U; ++lvl_idx) {
        sim.load_level(lvl_idx, false);
        std::vector<entt::entity> enemies{};
        for (auto e : sim.registry().view<EnemyAIComponent, HealthComponent>()) {
            enemies.push_back(e);
        }
        if (enemies.size() < 2U) {
            std::fprintf(stderr, "Action level %u should have >=2 enemies for combo test\n",
                         lvl_idx);
            return 121;
        }
        const wope::Vec2 origin = sim.level().player_spawn;
        for (auto e : enemies) {
            sim.damage_actor(e, 500.0F, WeaponType::Bat, {0.0F, 0.0F}, origin);
        }
        sim.step(FpcInputState{}, kFixedDt);

        if (sim.alive_enemy_count() != 0U || !sim.stage_enemies_cleared()) {
            std::fprintf(stderr, "Level %u did not mark stage_enemies_cleared\n", lvl_idx);
            return 122;
        }
        if (sim.score_state().max_combo < 2U || sim.score_state().stage_score == 0U) {
            std::fprintf(stderr, "Level %u combo (%u) or score (%u) not updated\n", lvl_idx,
                         sim.score_state().max_combo, sim.score_state().stage_score);
            return 123;
        }

        // Verify combo timer expires if we wait longer than kComboWindowSec while still playing.
        if (lvl_idx == 0U && sim.game_state() == GameState::Playing) {
            for (int i = 0; i < 240; ++i) {
                sim.step(FpcInputState{}, kFixedDt);
            }
            if (sim.score_state().combo_count != 0U) {
                std::fprintf(stderr, "Combo counter did not decay after combo window\n");
                return 124;
            }
        }

        // Regression check: interact_pressed / confirm_pressed outside ExitZone must NOT skip
        // the walk to the getaway car.
        if (lvl_idx == 0U && sim.game_state() == GameState::Playing) {
            if (sim.is_player_in_exit_zone()) {
                // Move player to a guaranteed walkable tile outside exit_zone_rect.
                const auto w_tiles = static_cast<wope::i32>(sim.level().width_tiles);
                const auto h_tiles = static_cast<wope::i32>(sim.level().height_tiles);
                for (wope::i32 ty = 1; ty < h_tiles - 1; ++ty) {
                    bool moved = false;
                    for (wope::i32 tx = 1; tx < w_tiles - 1; ++tx) {
                        if (!sim.level().is_tile_solid_for_movement(tx, ty)) {
                            const wope::Vec2 c = sim.level().tile_center(tx, ty);
                            const auto& ez = sim.level().exit_zone_rect;
                            const bool inside = c.x >= ez.x && c.x <= ez.x + ez.w && c.y >= ez.y &&
                                                c.y <= ez.y + ez.h;
                            if (!inside) {
                                teleport_player(sim, c);
                                moved = true;
                                break;
                            }
                        }
                    }
                    if (moved) {
                        break;
                    }
                }
            }
            for (int i = 0; i < 6; ++i) {
                sim.step(FpcInputState{.pickup_or_throw_pressed = true,
                                       .interact_pressed = true,
                                       .confirm_pressed = true},
                         kFixedDt);
            }
            if (sim.game_state() != GameState::Playing) {
                std::fprintf(stderr,
                             "interact/confirm outside ExitZone prematurely ended stage (state=%u)\n",
                             static_cast<unsigned>(sim.game_state()));
                return 127;
            }
        }

        // Enter exit zone and advance to next level.
        if (sim.game_state() == GameState::Playing) {
            const auto& ez = sim.level().exit_zone_rect;
            teleport_player(sim, {ez.x + ez.w * 0.5F, ez.y + ez.h * 0.5F});
            for (int i = 0; i < 10 && sim.game_state() == GameState::Playing; ++i) {
                sim.step(FpcInputState{}, kFixedDt);
            }
        }
        if (sim.game_state() != GameState::StageClear) {
            std::fprintf(stderr, "Reaching exit zone on cleared level %u did not enter StageClear\n",
                         lvl_idx);
            return 125;
        }
        sim.advance_to_next_level();
        if (sim.current_level_index() != lvl_idx + 1U) {
            std::fprintf(stderr, "advance_to_next_level failed from %u to %u\n", lvl_idx,
                         lvl_idx + 1U);
            return 126;
        }
    }

    return 0;
}

int test_rocket_wall_splash_and_low_cover_shielding() {
    struct RocketExplosionProbe {
        wope::u32 boss_explosions{0U};
        void on_explosion(const ExplosionEvent& evt) {
            if (evt.from_boss) {
                ++boss_explosions;
            }
        }
    };

    // 1. Boss rocket hitting a +X solid wall face must pull detonation origin back into open space
    //    so splash AoE hits an exposed actor >10px in front of the wall.
    {
        FpcSimulation sim{0x90C4E701ULL};
        sim.load_level(3U, false);

        // Clear existing enemies so only the controlled rocket affects the player.
        for (auto e : sim.registry().view<EnemyAIComponent, HealthComponent>()) {
            sim.registry().get<HealthComponent>(e).alive = false;
            sim.registry().get<HealthComponent>(e).hp = 0.0F;
        }

        const auto w_tiles = static_cast<wope::i32>(sim.level().width_tiles);
        const auto h_tiles = static_cast<wope::i32>(sim.level().height_tiles);
        wope::i32 wall_tx = -1;
        wope::i32 wall_ty = -1;
        for (wope::i32 ty = 2; ty < h_tiles - 2 && wall_tx < 0; ++ty) {
            for (wope::i32 tx = 4; tx < w_tiles - 1; ++tx) {
                const TileType t = sim.level().tile_at(tx, ty);
                const bool solid_wall = (t == TileType::WallOuter || t == TileType::WallInterior ||
                                         t == TileType::WallNeonTrim);
                if (solid_wall && !sim.level().is_tile_solid_for_movement(tx - 1, ty) &&
                    !sim.level().is_tile_solid_for_movement(tx - 2, ty) &&
                    !sim.level().is_tile_solid_for_movement(tx - 3, ty) &&
                    sim.level().tile_at(tx - 1, ty) != TileType::DoorFrame &&
                    sim.level().tile_at(tx - 2, ty) != TileType::DoorFrame) {
                    wall_tx = tx;
                    wall_ty = ty;
                    break;
                }
            }
        }
        if (wall_tx < 0) {
            std::fprintf(stderr, "Failed to find +X solid wall lane for rocket splash test\n");
            return 140;
        }

        RocketExplosionProbe probe{};
        sim.events().dispatcher().sink<ExplosionEvent>().connect<&RocketExplosionProbe::on_explosion>(probe);

        const wope::Vec2 player_pos = sim.level().tile_center(wall_tx - 2, wall_ty);
        teleport_player(sim, player_pos);
        auto& php = sim.registry().get<HealthComponent>(sim.player_entity());
        php.invuln_timer = 0.0F;
        const wope::f32 hp_before = php.hp;

        // Fire boss rocket heading +X away from the player straight into the solid wall tile.
        const wope::Vec2 rocket_start = sim.level().tile_center(wall_tx - 1, wall_ty);
        (void)sim.spawn_boss_rocket(entt::null, rocket_start, wope::Vec2{1.0F, 0.0F});

        for (int i = 0; i < 30 && probe.boss_explosions == 0U; ++i) {
            sim.step(FpcInputState{}, kFixedDt);
        }
        sim.events().dispatcher().sink<ExplosionEvent>().disconnect<&RocketExplosionProbe::on_explosion>(probe);

        if (probe.boss_explosions == 0U) {
            std::fprintf(stderr, "Boss rocket did not detonate on +X solid wall\n");
            return 141;
        }
        const auto& php_after = sim.registry().get<HealthComponent>(sim.player_entity());
        if (php_after.alive && php_after.hp >= hp_before) {
            std::fprintf(stderr,
                         "Boss rocket wall detonation dealt 0 splash damage to actor in front of wall\n");
            return 142;
        }
    }

    // 2. LowCover barrier must shield an actor directly behind it from rocket splash AoE.
    {
        FpcSimulation sim{0x90C4E702ULL};
        sim.load_level(3U, false);

        for (auto e : sim.registry().view<EnemyAIComponent, HealthComponent>()) {
            sim.registry().get<HealthComponent>(e).alive = false;
            sim.registry().get<HealthComponent>(e).hp = 0.0F;
        }

        const auto w_tiles = static_cast<wope::i32>(sim.level().width_tiles);
        const auto h_tiles = static_cast<wope::i32>(sim.level().height_tiles);
        wope::i32 lc_tx = -1;
        wope::i32 lc_ty = -1;
        wope::i32 dx = 0;
        wope::i32 dy = 0;
        for (wope::i32 ty = 2; ty < h_tiles - 2 && lc_tx < 0; ++ty) {
            for (wope::i32 tx = 2; tx < w_tiles - 2; ++tx) {
                if (sim.level().tile_at(tx, ty) != TileType::LowCover) {
                    continue;
                }
                if (!sim.level().is_tile_solid_for_movement(tx - 1, ty) &&
                    !sim.level().is_tile_solid_for_movement(tx + 1, ty)) {
                    lc_tx = tx;
                    lc_ty = ty;
                    dx = 1;
                    dy = 0;
                    break;
                }
                if (!sim.level().is_tile_solid_for_movement(tx, ty - 1) &&
                    !sim.level().is_tile_solid_for_movement(tx, ty + 1)) {
                    lc_tx = tx;
                    lc_ty = ty;
                    dx = 0;
                    dy = 1;
                    break;
                }
            }
        }
        if (lc_tx < 0) {
            std::fprintf(stderr, "Failed to find LowCover tile for splash shielding test\n");
            return 143;
        }

        const wope::Vec2 safe_pos = sim.level().tile_center(lc_tx + dx, lc_ty + dy);
        const wope::Vec2 blast_pos = sim.level().tile_center(lc_tx - dx, lc_ty - dy);
        teleport_player(sim, safe_pos);
        auto& php = sim.registry().get<HealthComponent>(sim.player_entity());
        php.invuln_timer = 0.0F;
        const wope::f32 hp_before = php.hp;

        sim.trigger_explosion(blast_pos, weapon_spec(WeaponType::BossRocketLauncher).blast_radius,
                              weapon_spec(WeaponType::BossRocketLauncher).damage, true, entt::null);

        const auto& php_after = sim.registry().get<HealthComponent>(sim.player_entity());
        if (!php_after.alive || php_after.hp < hp_before) {
            std::fprintf(stderr, "LowCover failed to shield player from rocket splash AoE\n");
            return 144;
        }
    }

    return 0;
}

int test_art_and_audio_invariants() {
    if (!is_strict_opaque_rgba(build_tileset_rgba(),
                               static_cast<wope::usize>(kTilesetWidth) * kTilesetHeight * 4U)) {
        std::fprintf(stderr, "Tileset RGBA failed strict opaque invariant\n");
        return 130;
    }
    if (!is_strict_cutout_rgba(build_actor_sheet_rgba(),
                               static_cast<wope::usize>(kActorSheetWidth) * kActorSheetHeight *
                                   4U)) {
        std::fprintf(stderr, "Actor sheet RGBA failed strict cutout invariant\n");
        return 131;
    }
    if (!is_strict_cutout_rgba(build_boss_sheet_rgba(),
                               static_cast<wope::usize>(kBossSheetWidth) * kBossSheetHeight * 4U)) {
        std::fprintf(stderr, "Boss sheet RGBA failed strict cutout invariant\n");
        return 132;
    }
    if (!is_strict_cutout_rgba(build_props_sheet_rgba(),
                               static_cast<wope::usize>(kPropSheetWidth) * kPropSheetHeight * 4U)) {
        std::fprintf(stderr, "Props sheet RGBA failed strict cutout invariant\n");
        return 133;
    }
    if (!is_strict_cutout_rgba(build_car_sheet_rgba(),
                               static_cast<wope::usize>(kCarSpriteWidth) * kCarSpriteHeight * 4U)) {
        std::fprintf(stderr, "Car sheet RGBA failed strict cutout invariant\n");
        return 134;
    }
    if (!is_strict_cutout_rgba(build_ui_icons_rgba(),
                               static_cast<wope::usize>(kUiIconSheetWidth) * kUiIconSheetHeight *
                                   4U)) {
        std::fprintf(stderr, "UI icons RGBA failed strict cutout invariant\n");
        return 135;
    }

    // Verify all 26 SFX entries produce non-empty, valid, deterministic tone sequences.
    const auto sfx_count = static_cast<wope::u8>(FpcSfxId::Count);
    for (wope::u8 i = 0U; i < sfx_count; ++i) {
        const auto id = static_cast<FpcSfxId>(i);
        const auto seq_a = FpcAudio::build_sfx_sequence(id);
        const auto seq_b = FpcAudio::build_sfx_sequence(id);
        if (seq_a.empty() || seq_a.size() != seq_b.size()) {
            std::fprintf(stderr, "SFX %u produced empty or non-deterministic sequence\n",
                         static_cast<unsigned>(i));
            return 136;
        }
        for (wope::usize n = 0U; n < seq_a.size(); ++n) {
            const auto& t = seq_a[n];
            const auto& tb = seq_b[n];
            if (!std::isfinite(t.freq_start_hz) || !std::isfinite(t.freq_end_hz) ||
                !std::isfinite(t.duration_sec) || !std::isfinite(t.volume) ||
                t.duration_sec <= 0.0F || t.volume <= 0.0F ||
                t.freq_start_hz != tb.freq_start_hz || t.duration_sec != tb.duration_sec) {
                std::fprintf(stderr, "SFX %u note %zu has invalid or non-deterministic params\n",
                             static_cast<unsigned>(i), n);
                return 137;
            }
        }
    }

    return 0;
}

}  // namespace

int main() {
    if (const int rc = test_levels_and_spatial(); rc != 0) {
        return rc;
    }
    if (const int rc = test_state_machine_and_restart(); rc != 0) {
        return rc;
    }
    if (const int rc = test_bat_glass_and_doors(); rc != 0) {
        return rc;
    }
    if (const int rc = test_pistol_and_noise_alert(); rc != 0) {
        return rc;
    }
    if (const int rc = test_shotgun_cone(); rc != 0) {
        return rc;
    }
    if (const int rc = test_grenade_throw_bounce_and_blast(); rc != 0) {
        return rc;
    }
    if (const int rc = test_pickup_swap_and_throw(); rc != 0) {
        return rc;
    }
    if (const int rc = test_boss_fight_and_victory(); rc != 0) {
        return rc;
    }
    if (const int rc = test_progression_combo_and_rank(); rc != 0) {
        return rc;
    }
    if (const int rc = test_rocket_wall_splash_and_low_cover_shielding(); rc != 0) {
        return rc;
    }
    if (const int rc = test_art_and_audio_invariants(); rc != 0) {
        return rc;
    }

    std::printf("All Florida Phone Call headless simulation, level, art, and audio tests passed.\n");
    return 0;
}
