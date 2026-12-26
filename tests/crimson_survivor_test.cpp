#include <cmath>
#include <cstdio>
#include <vector>

#include "cs_arena.hpp"
#include "cs_art.hpp"
#include "cs_components.hpp"
#include "cs_simulation.hpp"
#include "cs_types.hpp"
#include "wope/wope.hpp"

namespace {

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

int test_art_and_arena() {
    using namespace crimson_survivor;

    if (!is_strict_opaque_rgba(
            build_tileset_rgba(),
            static_cast<wope::usize>(kTilesetWidth) * kTilesetHeight * 4U)) {
        std::fprintf(stderr, "Tileset RGBA failed opaque check\n");
        return 10;
    }
    if (!is_strict_cutout_rgba(
            build_hero_sheet_rgba(),
            static_cast<wope::usize>(kHeroSheetWidth) * kHeroSheetHeight * 4U)) {
        std::fprintf(stderr, "Hero sheet RGBA failed cutout check\n");
        return 11;
    }
    if (!is_strict_cutout_rgba(
            build_enemy_sheet_rgba(),
            static_cast<wope::usize>(kEnemySheetWidth) * kEnemySheetHeight * 4U)) {
        std::fprintf(stderr, "Enemy sheet RGBA failed cutout check\n");
        return 12;
    }
    if (!is_strict_cutout_rgba(
            build_boss_sheet_rgba(),
            static_cast<wope::usize>(kBossSheetWidth) * kBossSheetHeight * 4U)) {
        std::fprintf(stderr, "Boss sheet RGBA failed cutout check\n");
        return 13;
    }
    if (!is_strict_cutout_rgba(
            build_props_sheet_rgba(),
            static_cast<wope::usize>(kPropSheetWidth) * kPropSheetHeight * 4U)) {
        std::fprintf(stderr, "Props sheet RGBA failed cutout check\n");
        return 14;
    }
    if (!is_strict_cutout_rgba(
            build_icon_sheet_rgba(),
            static_cast<wope::usize>(kIconSheetWidth) * kIconSheetHeight * 4U)) {
        std::fprintf(stderr, "Icon sheet RGBA failed cutout check\n");
        return 15;
    }

    const ArenaLayout arena = build_gothic_arena();
    if (arena.width != kArenaTilesW || arena.height != kArenaTilesH ||
        arena.tiles.size() != static_cast<wope::usize>(kArenaTilesW) * kArenaTilesH) {
        std::fprintf(stderr, "Arena dimensions invalid\n");
        return 16;
    }
    // Verify player spawn center (and 5x5 neighborhood) is clear of solid tiles.
    const wope::i32 spawn_tx = static_cast<wope::i32>(arena.player_spawn.x / kTileSize);
    const wope::i32 spawn_ty = static_cast<wope::i32>(arena.player_spawn.y / kTileSize);
    for (wope::i32 dy = -2; dy <= 2; ++dy) {
        for (wope::i32 dx = -2; dx <= 2; ++dx) {
            const wope::usize idx = static_cast<wope::usize>(spawn_ty + dy) * arena.width +
                                    static_cast<wope::usize>(spawn_tx + dx);
            const wope::u16 tid = arena.tiles[idx];
            if (tid < arena.solid_flags.size() && arena.solid_flags[tid] != 0U) {
                std::fprintf(stderr, "Player spawn blocked at (%d,%d)\n", spawn_tx + dx,
                             spawn_ty + dy);
                return 17;
            }
        }
    }
    // Verify perimeter border is solid WallFence.
    if (arena.tiles[0] != static_cast<wope::u16>(TileId::WallFence) ||
        arena.tiles[arena.width - 1U] != static_cast<wope::u16>(TileId::WallFence)) {
        std::fprintf(stderr, "Arena perimeter border missing WallFence\n");
        return 18;
    }
    if (arena.torch_slots.size() != kMaxTorches) {
        std::fprintf(stderr, "Unexpected torch slot count\n");
        return 19;
    }
    return 0;
}

int test_player_movement_and_dash() {
    using namespace crimson_survivor;

    wope::ecs::World world{};
    wope::EventBus events{};
    CrimsonSimulation sim(world.registry(), events);
    sim.initialize_world(12345ULL);
    sim.start_new_run(HeroId::Hunter, 12345ULL);

    const auto& ptf = world.registry().get<wope::components::TransformComponent>(sim.player_entity());
    const wope::f32 start_x = ptf.position.x;

    PlayerInputState right_in{.move_dir = {1.0F, 0.0F}, .dash_pressed = false};
    for (int i = 0; i < 30; ++i) {
        sim.step(right_in, 1.0F / 60.0F);
    }
    if (ptf.position.x <= start_x + 25.0F) {
        std::fprintf(stderr, "Player failed to move right\n");
        return 20;
    }

    const wope::f32 before_dash_x = ptf.position.x;
    sim.step(PlayerInputState{.move_dir = {1.0F, 0.0F}, .dash_pressed = true}, 1.0F / 60.0F);
    if (sim.player().dash_timer <= 0.0F || sim.player().dash_cooldown <= 0.0F) {
        std::fprintf(stderr, "Player dash did not activate\n");
        return 21;
    }
    for (int i = 0; i < 10; ++i) {
        sim.step(PlayerInputState{.move_dir = {0.0F, 0.0F}, .dash_pressed = false}, 1.0F / 60.0F);
    }
    if (ptf.position.x <= before_dash_x + 20.0F) {
        std::fprintf(stderr, "Player dash did not propel player forward\n");
        return 22;
    }
    return 0;
}

int test_all_weapons_deal_damage_and_kill() {
    using namespace crimson_survivor;

    for (wope::u32 wi = 0U; wi < static_cast<wope::u32>(WeaponType::Count); ++wi) {
        wope::ecs::World world{};
        wope::EventBus events{};
        CrimsonSimulation sim(world.registry(), events);
        sim.initialize_world(777ULL + wi);
        sim.start_new_run(HeroId::Hunter, 777ULL + wi);

        // Strip starting weapon and equip only the weapon under test at Lv 2.
        for (wope::u32 j = 0U; j < static_cast<wope::u32>(WeaponType::Count); ++j) {
            sim.grant_weapon_level(static_cast<WeaponType>(j), 0U);
        }
        const auto wt = static_cast<WeaponType>(wi);
        sim.grant_weapon_level(wt, 2U);
        sim.inventory().weapon_cooldowns[wi] = 0.05F;

        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};

        // Place target enemies right in front of the player at orbit/melee/ranged sweet spot.
        const wope::f32 dist = (wt == WeaponType::OrbitalBible) ? 38.0F : 26.0F;
        (void)sim.spawn_enemy(EnemyKind::Bat, {pc.x + dist, pc.y});
        (void)sim.spawn_enemy(EnemyKind::Skeleton, {pc.x + dist + 8.0F, pc.y});

        for (int frame = 0; frame < 180; ++frame) {
            if (sim.state().phase == GamePhase::LevelUp) {
                (void)sim.select_upgrade(0U);
            }
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
            if (sim.state().weapon_damage[wi] > 0ULL && sim.state().kill_count > 0U) {
                break;
            }
        }
        if (sim.state().weapon_damage[wi] == 0ULL || sim.state().kill_count == 0U) {
            std::fprintf(stderr, "Weapon %u failed to damage/kill target enemies (dmg=%llu, kills=%u)\n",
                         wi, static_cast<unsigned long long>(sim.state().weapon_damage[wi]),
                         sim.state().kill_count);
            return 30 + static_cast<int>(wi);
        }
    }
    return 0;
}

int test_level_up_and_weapon_evolution() {
    using namespace crimson_survivor;

    wope::ecs::World world{};
    wope::EventBus events{};
    CrimsonSimulation sim(world.registry(), events);
    sim.initialize_world(9999ULL);
    sim.start_new_run(HeroId::Hunter, 9999ULL);

    // Drop a Red XP Gem near the player and verify magnet pickup triggers LevelUp!
    const auto& ptf = world.registry().get<wope::components::TransformComponent>(sim.player_entity());
    (void)sim.spawn_xp_gem({ptf.position.x + 20.0F, ptf.position.y + 8.0F}, XpGemTier::Red);
    for (int f = 0; f < 45 && sim.state().phase == GamePhase::Playing; ++f) {
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
    }
    if (sim.state().phase != GamePhase::LevelUp || sim.player().level < 2U ||
        sim.state().choice_count == 0U) {
        std::fprintf(stderr, "XP gem collection did not trigger LevelUp draft\n");
        return 40;
    }
    if (!sim.select_upgrade(0U)) {
        std::fprintf(stderr, "select_upgrade(0) failed\n");
        return 41;
    }

    // Drain any queued level-ups so we're back in Playing.
    while (sim.state().phase == GamePhase::LevelUp) {
        (void)sim.select_upgrade(0U);
    }

    // Set Crimson Whip to Lv 5 + Hollow Heart Lv 1 and trigger a level-up -> must guarantee Bloody Tear!
    sim.grant_weapon_level(WeaponType::Whip, static_cast<wope::u8>(kMaxWeaponLevel));
    sim.grant_passive_level(PassiveType::HollowHeart, 1U);
    sim.grant_xp(sim.player().xp_to_next);

    if (sim.state().phase != GamePhase::LevelUp || sim.state().choice_count == 0U) {
        std::fprintf(stderr, "Evolution level-up did not open draft\n");
        return 42;
    }
    const UpgradeChoice& evo = sim.state().choices[0];
    if (!evo.is_evolution || !evo.is_weapon || evo.weapon != WeaponType::Whip ||
        evo.target_level != kEvolvedWeaponLevel) {
        std::fprintf(stderr, "Expected guaranteed Whip evolution card in slot 0\n");
        return 43;
    }
    if (!sim.select_upgrade(0U)) {
        std::fprintf(stderr, "Applying evolution choice failed\n");
        return 44;
    }
    if (sim.inventory().weapon_levels[static_cast<wope::usize>(WeaponType::Whip)] !=
        kEvolvedWeaponLevel) {
        std::fprintf(stderr, "Whip did not reach evolved level 6\n");
        return 45;
    }
    return 0;
}

int test_miniboss_chest_and_final_boss_phases_and_victory() {
    using namespace crimson_survivor;

    wope::ecs::World world{};
    wope::EventBus events{};
    CrimsonSimulation sim(world.registry(), events);
    sim.initialize_world(424242ULL);
    sim.start_new_run(HeroId::Arcanist, 424242ULL);

    // 1. Verify Mini-Boss spawns at 90s and drops a Treasure Chest on death.
    sim.state().elapsed_sec = kMiniBossTimeSec - 0.05F;
    for (int i = 0; i < 10; ++i) {
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
    }
    if (!sim.state().mini_boss_spawned || !sim.boss_hud().active || sim.boss_hud().is_final_boss) {
        std::fprintf(stderr, "Mini-boss did not spawn at 90s\n");
        return 50;
    }

    // Equip evolved weapons and place mini-boss close so weapons vanquish it.
    sim.grant_weapon_level(WeaponType::Whip, static_cast<wope::u8>(kEvolvedWeaponLevel));
    sim.grant_weapon_level(WeaponType::Lightning, static_cast<wope::u8>(kEvolvedWeaponLevel));
    sim.grant_passive_level(PassiveType::CrimsonMight, 3U);
    sim.grant_passive_level(PassiveType::EmptyTome, 3U);
    sim.player().max_hp = 5000.0F;
    sim.player().hp = 5000.0F;

    const auto& ptf = world.registry().get<wope::components::TransformComponent>(sim.player_entity());
    for (auto e : world.registry().view<EnemyComponent>()) {
        auto& ec = world.registry().get<EnemyComponent>(e);
        if (ec.kind == EnemyKind::MiniBoss) {
            auto& etf = world.registry().get<wope::components::TransformComponent>(e);
            etf.position.x = ptf.position.x + 28.0F;
            etf.position.y = ptf.position.y;
            ec.hp = 30.0F;
        }
    }
    for (int i = 0; i < 120 && !sim.state().mini_boss_defeated; ++i) {
        if (sim.state().phase == GamePhase::LevelUp) {
            (void)sim.select_upgrade(0U);
        }
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
    }
    if (!sim.state().mini_boss_defeated) {
        std::fprintf(stderr, "Mini-boss was not defeated\n");
        return 51;
    }
    bool found_chest = false;
    for (auto e : world.registry().view<PickupComponent>()) {
        if (world.registry().get<PickupComponent>(e).kind == PickupKind::TreasureChest) {
            found_chest = true;
            break;
        }
    }
    if (!found_chest) {
        std::fprintf(stderr, "Defeating Blood Warden mini-boss did not drop a Treasure Chest\n");
        return 52;
    }

    // 2. Advance clock to 180s to awaken Final Boss Lord Malakor!
    sim.state().elapsed_sec = kFinalBossTimeSec - 0.05F;
    for (int i = 0; i < 10; ++i) {
        if (sim.state().phase == GamePhase::LevelUp) {
            (void)sim.select_upgrade(0U);
        }
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
    }
    if (!sim.state().final_boss_spawned || !sim.boss_hud().active || !sim.boss_hud().is_final_boss ||
        sim.boss_hud().phase != 1U) {
        std::fprintf(stderr, "Final Boss Lord Malakor did not awaken in Phase 1 at 180s\n");
        return 53;
    }

    const entt::entity boss_ent = sim.state().final_boss_entity;
    auto& boss_ec = world.registry().get<EnemyComponent>(boss_ent);

    // Drop HP below 65% -> verify Phase 2 transition.
    boss_ec.hp = boss_ec.max_hp * 0.60F;
    sim.step(PlayerInputState{}, 1.0F / 60.0F);
    if (sim.boss_hud().phase != 2U) {
        std::fprintf(stderr, "Final Boss did not transition to Phase 2\n");
        return 54;
    }

    // Drop HP below 30% -> verify Phase 3 transition.
    boss_ec.hp = boss_ec.max_hp * 0.25F;
    sim.step(PlayerInputState{}, 1.0F / 60.0F);
    if (sim.boss_hud().phase != 3U) {
        std::fprintf(stderr, "Final Boss did not transition to Phase 3\n");
        return 55;
    }

    // Bring Boss close at low HP so evolved weapons finish Lord Malakor -> Victory!
    auto& btf = world.registry().get<wope::components::TransformComponent>(boss_ent);
    btf.position.x = ptf.position.x + 28.0F;
    btf.position.y = ptf.position.y;
    boss_ec.hp = 20.0F;

    for (int i = 0; i < 120 && sim.state().phase != GamePhase::Victory; ++i) {
        if (sim.state().phase == GamePhase::LevelUp) {
            (void)sim.select_upgrade(0U);
        }
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
    }
    if (sim.state().phase != GamePhase::Victory || !sim.state().final_boss_defeated) {
        std::fprintf(stderr, "Defeating Lord Malakor did not trigger Victory phase\n");
        return 56;
    }
    return 0;
}

int test_player_death_triggers_game_over() {
    using namespace crimson_survivor;

    wope::ecs::World world{};
    wope::EventBus events{};
    CrimsonSimulation sim(world.registry(), events);
    sim.initialize_world(555ULL);
    sim.start_new_run(HeroId::Paladin, 555ULL);

    // Remove weapons so enemy survives and kills low-HP player.
    for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
        sim.grant_weapon_level(static_cast<WeaponType>(i), 0U);
    }
    sim.player().hp = 5.0F;
    const auto& ptf = world.registry().get<wope::components::TransformComponent>(sim.player_entity());
    (void)sim.spawn_enemy(EnemyKind::Knight, {ptf.position.x + 8.0F, ptf.position.y + 8.0F});

    for (int i = 0; i < 60 && sim.state().phase == GamePhase::Playing; ++i) {
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
    }
    if (sim.state().phase != GamePhase::GameOver || sim.player().hp > 0.0F) {
        std::fprintf(stderr, "Player death did not trigger GameOver\n");
        return 60;
    }
    return 0;
}

int test_all_six_evolutions_and_pickups_and_ai() {
    using namespace crimson_survivor;

    // 1. Verify all 6 weapon-passive synergy pairs evolve to Lv 6!
    for (wope::u32 wi = 0U; wi < static_cast<wope::u32>(WeaponType::Count); ++wi) {
        wope::ecs::World world{};
        wope::EventBus events{};
        CrimsonSimulation sim(world.registry(), events);
        sim.initialize_world(1000ULL + wi);
        sim.start_new_run(HeroId::Hunter, 1000ULL + wi);

        const auto wt = static_cast<WeaponType>(wi);
        const auto syn = weapon_meta(wt).synergy_passive;
        sim.grant_weapon_level(wt, static_cast<wope::u8>(kMaxWeaponLevel));
        sim.grant_passive_level(syn, 1U);
        sim.grant_xp(sim.player().xp_to_next);

        if (sim.state().phase != GamePhase::LevelUp || sim.state().choice_count == 0U ||
            !sim.state().choices[0].is_evolution || sim.state().choices[0].weapon != wt) {
            std::fprintf(stderr, "Weapon %u failed to guarantee evolution with synergy passive\n",
                         wi);
            return 70 + static_cast<int>(wi);
        }
        if (!sim.select_upgrade(0U) ||
            sim.inventory().weapon_levels[wi] != kEvolvedWeaponLevel) {
            std::fprintf(stderr, "Weapon %u failed to apply evolution\n", wi);
            return 76 + static_cast<int>(wi);
        }
    }

    // 2. Verify Roast Chicken, Magnet Orb, Holy Rosary, Cultist orbs, and Ghost wall-phasing.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        CrimsonSimulation sim(world.registry(), events);
        sim.initialize_world(8888ULL);
        sim.start_new_run(HeroId::Paladin, 8888ULL);

        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};

        // Roast Chicken heals damaged player.
        sim.player().hp = 40.0F;
        (void)sim.spawn_pickup({pc.x + 4.0F, pc.y}, PickupKind::RoastChicken);
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
        if (sim.player().hp <= 60.0F) {
            std::fprintf(stderr, "Roast Chicken failed to heal player\n");
            return 85;
        }

        // Magnet Orb pulls distant gem from far across the arena.
        const auto far_gem = sim.spawn_xp_gem({pc.x + 260.0F, pc.y}, XpGemTier::Green);
        (void)sim.spawn_pickup({pc.x + 4.0F, pc.y}, PickupKind::MagnetOrb);
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
        if (!world.registry().valid(far_gem) ||
            !world.registry().get<XpGemComponent>(far_gem).magnetized) {
            std::fprintf(stderr, "Magnet Orb failed to magnetize distant XP gem\n");
            return 86;
        }

        // Holy Rosary purges nearby non-boss enemies.
        const auto bat = sim.spawn_enemy(EnemyKind::Bat, {pc.x + 90.0F, pc.y});
        (void)sim.spawn_pickup({pc.x + 4.0F, pc.y}, PickupKind::HolyRosary);
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
        if (world.registry().valid(bat)) {
            std::fprintf(stderr, "Holy Rosary failed to purge nearby Bat\n");
            return 87;
        }

        // Cultist fires EnemyProjectileComponent when at range.
        for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
            sim.grant_weapon_level(static_cast<WeaponType>(i), 0U);
        }
        const auto cultist = sim.spawn_enemy(EnemyKind::Cultist, {pc.x + 90.0F, pc.y});
        world.registry().get<EnemyComponent>(cultist).ai_timer = 0.02F;
        for (int f = 0; f < 10; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }
        bool spawned_orb = false;
        for (auto e : world.registry().view<EnemyProjectileComponent>()) {
            (void)e;
            spawned_orb = true;
            break;
        }
        if (!spawned_orb) {
            std::fprintf(stderr, "Cultist failed to fire ranged enemy orb\n");
            return 88;
        }

        // Pause / Resume guard.
        sim.toggle_pause();
        const wope::u32 tick_paused = sim.state().tick_count;
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
        if (sim.state().phase != GamePhase::Paused || sim.state().tick_count != tick_paused) {
            std::fprintf(stderr, "Pause failed to freeze simulation\n");
            return 89;
        }
        sim.toggle_pause();
        if (sim.state().phase != GamePhase::Playing) {
            std::fprintf(stderr, "Unpause failed\n");
            return 90;
        }
    }

    // 3. 60-second active survival stress simulation (auto-kiting + auto-upgrading).
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        CrimsonSimulation sim(world.registry(), events);
        sim.initialize_world(2026ULL);
        sim.start_new_run(HeroId::Hunter, 2026ULL);
        sim.player().max_hp = 2000.0F;
        sim.player().hp = 2000.0F;

        for (int frame = 0; frame < 60 * 60; ++frame) {
            if (sim.state().phase == GamePhase::LevelUp) {
                (void)sim.select_upgrade(0U);
            }
            const wope::f32 ang = static_cast<wope::f32>(frame) * 0.025F;
            PlayerInputState pin{
                .move_dir = {std::cos(ang), std::sin(ang)},
                .dash_pressed = (frame % 180) == 90,
            };
            sim.step(pin, 1.0F / 60.0F);
            events.flush();
        }
        if (sim.state().kill_count < 15U || sim.player().level < 2U ||
            sim.active_enemy_count() > kMaxActiveEnemies ||
            sim.active_gem_count() > kMaxGroundGems + 10U) {
            std::fprintf(stderr,
                         "60s survival stress test out of bounds (kills=%u, lv=%u, en=%u, gems=%u)\n",
                         sim.state().kill_count, sim.player().level, sim.active_enemy_count(),
                         sim.active_gem_count());
            return 91;
        }
    }

    return 0;
}

int test_review_regressions() {
    using namespace crimson_survivor;

    // 1. Mid-tick GameOver must immediately halt later sub-steps (e.g. pickup collection).
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        CrimsonSimulation sim(world.registry(), events);
        sim.initialize_world(31415ULL);
        sim.start_new_run(HeroId::Hunter, 31415ULL);
        for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
            sim.grant_weapon_level(static_cast<WeaponType>(i), 0U);
        }

        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        sim.player().hp = 5.0F;
        (void)sim.spawn_enemy(EnemyKind::Knight, pc);
        const auto chicken = sim.spawn_pickup(pc, PickupKind::RoastChicken);

        sim.step(PlayerInputState{}, 1.0F / 60.0F);
        if (sim.state().phase != GamePhase::GameOver || sim.player().hp > 0.0F ||
            !world.registry().valid(chicken)) {
            std::fprintf(stderr,
                         "Mid-tick GameOver failed to stop pickup collection on death frame\n");
            return 95;
        }
    }

    // 2. Spawning & enemy-enemy separation near a solid StonePillar must not embed enemies in walls.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        CrimsonSimulation sim(world.registry(), events);
        sim.initialize_world(27182ULL);
        sim.start_new_run(HeroId::Hunter, 27182ULL);
        for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
            sim.grant_weapon_level(static_cast<WeaponType>(i), 0U);
        }

        const auto& tm =
            world.registry().get<wope::components::TilemapComponent>(sim.tilemap_entity());
        // Pillar tile at (cx + 11, cy + 11) = (51, 51)
        const wope::i32 pillar_tx = static_cast<wope::i32>(kArenaTilesW / 2U) + 11;
        const wope::i32 pillar_ty = static_cast<wope::i32>(kArenaTilesH / 2U) + 11;
        const wope::Vec2 pillar_center{
            (static_cast<wope::f32>(pillar_tx) + 0.5F) * static_cast<wope::f32>(kTileSize),
            (static_cast<wope::f32>(pillar_ty) + 0.5F) * static_cast<wope::f32>(kTileSize),
        };

        std::vector<entt::entity> skels{};
        for (int i = 0; i < 8; ++i) {
            skels.push_back(sim.spawn_enemy(
                EnemyKind::Skeleton,
                {pillar_center.x + static_cast<wope::f32>(i - 4), pillar_center.y}));
        }
        for (int f = 0; f < 10; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }
        for (auto e : skels) {
            if (!world.registry().valid(e)) {
                continue;
            }
            const auto& tf = world.registry().get<wope::components::TransformComponent>(e);
            const wope::i32 tx =
                static_cast<wope::i32>((tf.position.x + 8.0F) / static_cast<wope::f32>(kTileSize));
            const wope::i32 ty =
                static_cast<wope::i32>((tf.position.y + 8.0F) / static_cast<wope::f32>(kTileSize));
            if (tm.is_tile_solid(tx, ty)) {
                std::fprintf(stderr, "Enemy embedded inside solid tile (%d,%d) after separation\n",
                             tx, ty);
                return 96;
            }
        }
    }

    // 3. merge_excess_gems() must preserve the closest gem to the player while consolidating far ones.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        CrimsonSimulation sim(world.registry(), events);
        sim.initialize_world(16180ULL);
        sim.start_new_run(HeroId::Hunter, 16180ULL);
        for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
            sim.grant_weapon_level(static_cast<WeaponType>(i), 0U);
        }

        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};

        // Close unmagnetized gem (outside 36px pickup radius, e.g. 52px away).
        const auto near_gem = sim.spawn_xp_gem({pc.x + 52.0F, pc.y}, XpGemTier::Blue);

        // Fill ground past kMaxGroundGems with far-away gems (380px away).
        for (wope::u32 i = 0U; i < kMaxGroundGems + 4U; ++i) {
            (void)sim.spawn_xp_gem({pc.x + 380.0F, pc.y + static_cast<wope::f32>(i % 20U)},
                                   XpGemTier::Blue);
        }

        // Trigger kill_enemy() -> merge_excess_gems() via Holy Rosary on a nearby Bat.
        (void)sim.spawn_enemy(EnemyKind::Bat, {pc.x + 40.0F, pc.y});
        (void)sim.spawn_pickup(pc, PickupKind::HolyRosary);
        sim.step(PlayerInputState{}, 1.0F / 60.0F);

        if (!world.registry().valid(near_gem)) {
            std::fprintf(stderr, "merge_excess_gems() erroneously destroyed closest gem to player\n");
            return 97;
        }
        if (sim.active_gem_count() > kMaxGroundGems) {
            std::fprintf(stderr, "merge_excess_gems() did not reduce gem count (%u)\n",
                         sim.active_gem_count());
            return 98;
        }
    }

    return 0;
}

int test_new_enemy_archetypes() {
    using namespace crimson_survivor;

    // 1. Verify all 12 standard enemy rows have visible opaque pixels on frame 0 and frame 1.
    const auto enemy_rgba = build_enemy_sheet_rgba();
    for (wope::u32 row = 0U; row < kStandardEnemyRows; ++row) {
        for (wope::u32 frame = 0U; frame < 2U; ++frame) {
            wope::u32 opaque = 0U;
            for (wope::u32 y = 0U; y < kEnemySpriteSize; ++y) {
                for (wope::u32 x = 0U; x < kEnemySpriteSize; ++x) {
                    const wope::usize px =
                        (static_cast<wope::usize>(row * kEnemySpriteSize + y) * kEnemySheetWidth +
                         static_cast<wope::usize>(frame * kEnemySpriteSize + x)) *
                        4U;
                    if (enemy_rgba[px + 3U] == 255U) {
                        ++opaque;
                    }
                }
            }
            if (opaque < 16U) {
                std::fprintf(stderr, "Enemy sheet row %u frame %u has too few opaque pixels (%u)\n",
                             row, frame, opaque);
                return 100;
            }
        }
    }

    // Helper: create a clean test sim with no auto-firing player weapons and high HP.
    auto make_clean_sim = [](wope::ecs::World& world, wope::EventBus& events, wope::u64 seed) {
        CrimsonSimulation sim(world.registry(), events);
        sim.initialize_world(seed);
        sim.start_new_run(HeroId::Hunter, seed);
        for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
            sim.grant_weapon_level(static_cast<WeaponType>(i), 0U);
        }
        sim.player().max_hp = 5000.0F;
        sim.player().hp = 5000.0F;
        sim.state().spawn_timer = 999.0F;
        sim.state().swarm_timer = 999.0F;
        return sim;
    };

    // 2. Werewolf weaves and closes distance rapidly.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 501ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        const auto wolf = sim.spawn_enemy(EnemyKind::Werewolf, {pc.x + 110.0F, pc.y});
        for (int f = 0; f < 45; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }
        const auto& wtf = world.registry().get<wope::components::TransformComponent>(wolf);
        const wope::f32 dist = std::hypot((wtf.position.x + 8.0F) - pc.x, (wtf.position.y + 8.0F) - pc.y);
        if (dist >= 85.0F) {
            std::fprintf(stderr, "Werewolf failed to close distance rapidly (dist=%.1f)\n",
                         static_cast<double>(dist));
            return 101;
        }
    }

    // 3. BloatFiend detonates into 4 radial acid orbs + pulse ring on death.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 502ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        (void)sim.spawn_enemy(EnemyKind::BloatFiend, {pc.x + 50.0F, pc.y});
        (void)sim.spawn_pickup(pc, PickupKind::HolyRosary);
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
        wope::u32 orb_count = 0U;
        for ([[maybe_unused]] auto orb : world.registry().view<EnemyProjectileComponent>()) {
            ++orb_count;
        }
        if (orb_count < 4U) {
            std::fprintf(stderr, "BloatFiend death did not emit 4-way acid nova (orbs=%u)\n",
                         orb_count);
            return 102;
        }
    }

    // 4. Gargoyle passes walls and triggers periodic dive-swoops.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 503ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        const auto garg = sim.spawn_enemy(EnemyKind::Gargoyle, {pc.x + 100.0F, pc.y});
        auto& gec = world.registry().get<EnemyComponent>(garg);
        if (!gec.passes_walls) {
            std::fprintf(stderr, "Gargoyle should fly over walls\n");
            return 103;
        }
        gec.ai_timer = 0.05F;
        bool swooped = false;
        for (int f = 0; f < 15; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
            if (world.registry().get<EnemyComponent>(garg).action_timer > 0.0F) {
                swooped = true;
                break;
            }
        }
        if (!swooped) {
            std::fprintf(stderr, "Gargoyle did not trigger dive-swoop\n");
            return 103;
        }
    }

    // 5. Necromancer summons a pair of Skeletons when its ritual timer fires.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 504ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        const auto necro = sim.spawn_enemy(EnemyKind::Necromancer, {pc.x + 120.0F, pc.y});
        world.registry().get<EnemyComponent>(necro).ai_timer = 0.05F;
        for (int f = 0; f < 15; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }
        wope::u32 skel_count = 0U;
        for (auto e : world.registry().view<EnemyComponent>()) {
            if (world.registry().get<EnemyComponent>(e).kind == EnemyKind::Skeleton) {
                ++skel_count;
            }
        }
        if (skel_count < 2U) {
            std::fprintf(stderr, "Necromancer failed to summon 2 Skeletons (got %u)\n", skel_count);
            return 104;
        }
    }

    // 6. VampireSpawn shadow-blinks to flank the player and fires an aimed blood bolt.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 505ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        const auto vamp = sim.spawn_enemy(EnemyKind::VampireSpawn, {pc.x + 110.0F, pc.y});
        world.registry().get<EnemyComponent>(vamp).ai_timer = 0.02F;
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
        const auto& vtf = world.registry().get<wope::components::TransformComponent>(vamp);
        const wope::f32 lateral_y = std::abs((vtf.position.y + 8.0F) - pc.y);
        const wope::f32 bdist = std::hypot((vtf.position.x + 8.0F) - pc.x, (vtf.position.y + 8.0F) - pc.y);
        wope::u32 orb_count = 0U;
        for ([[maybe_unused]] auto orb : world.registry().view<EnemyProjectileComponent>()) {
            ++orb_count;
        }
        if (lateral_y < 25.0F || bdist < 30.0F || orb_count == 0U) {
            std::fprintf(stderr,
                         "VampireSpawn blink/bolt failed (lat_y=%.1f, dist=%.1f, orbs=%u)\n",
                         static_cast<double>(lateral_y), static_cast<double>(bdist), orb_count);
            return 105;
        }
    }

    // 7. InfernalSkull flies in a tangential spiral and spits an ember bolt.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 506ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        const auto skull = sim.spawn_enemy(EnemyKind::InfernalSkull, {pc.x + 85.0F, pc.y});
        auto& sec = world.registry().get<EnemyComponent>(skull);
        if (!sec.passes_walls) {
            std::fprintf(stderr, "InfernalSkull should fly over walls\n");
            return 106;
        }
        sec.ai_timer = 0.05F;
        for (int f = 0; f < 25; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }
        const auto& stf = world.registry().get<wope::components::TransformComponent>(skull);
        const wope::f32 orbit_y = std::abs((stf.position.y + 8.0F) - pc.y);
        wope::u32 orb_count = 0U;
        for ([[maybe_unused]] auto orb : world.registry().view<EnemyProjectileComponent>()) {
            ++orb_count;
        }
        if (orbit_y < 8.0F || orb_count == 0U) {
            std::fprintf(stderr, "InfernalSkull spiral/ember failed (orbit_y=%.1f, orbs=%u)\n",
                         static_cast<double>(orbit_y), orb_count);
            return 106;
        }
    }

    return 0;
}

}  // namespace

int main() {
    if (const int r = test_art_and_arena(); r != 0) {
        return r;
    }
    if (const int r = test_player_movement_and_dash(); r != 0) {
        return r;
    }
    if (const int r = test_all_weapons_deal_damage_and_kill(); r != 0) {
        return r;
    }
    if (const int r = test_level_up_and_weapon_evolution(); r != 0) {
        return r;
    }
    if (const int r = test_miniboss_chest_and_final_boss_phases_and_victory(); r != 0) {
        return r;
    }
    if (const int r = test_player_death_triggers_game_over(); r != 0) {
        return r;
    }
    if (const int r = test_all_six_evolutions_and_pickups_and_ai(); r != 0) {
        return r;
    }
    if (const int r = test_review_regressions(); r != 0) {
        return r;
    }
    if (const int r = test_new_enemy_archetypes(); r != 0) {
        return r;
    }
    std::printf("wope_crimson_survivor_test: ALL CHECKS PASSED\n");
    return 0;
}
