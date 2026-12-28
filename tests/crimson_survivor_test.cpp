#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "cs_arena.hpp"
#include "cs_art.hpp"
#include "cs_components.hpp"
#include "cs_render.hpp"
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

int test_destructible_props_smoke_and_vfx() {
    using namespace crimson_survivor;

    // 1. Verify all 5 destructible prop kinds x 4 progressive stages + extra decals are strict
    // cutout pixel art with visible opaque pixels.
    const auto props_rgba = build_props_sheet_rgba();
    auto check_prop_cell = [&](wope::u32 cell_idx, wope::u32 min_opaque, const char* label) -> bool {
        const wope::u32 cx = (cell_idx % kPropSheetCols) * kPropSpriteSize;
        const wope::u32 cy = (cell_idx / kPropSheetCols) * kPropSpriteSize;
        wope::u32 opaque = 0U;
        for (wope::u32 y = 0U; y < kPropSpriteSize; ++y) {
            for (wope::u32 x = 0U; x < kPropSpriteSize; ++x) {
                const wope::usize idx =
                    (static_cast<wope::usize>(cy + y) * kPropSheetWidth + (cx + x)) * 4U;
                const wope::u8 a = props_rgba[idx + 3U];
                if (a != 0U && a != 255U) {
                    std::fprintf(stderr, "Prop cell %u (%s) has semi-transparent pixel\n", cell_idx,
                                 label);
                    return false;
                }
                if (a == 255U) {
                    ++opaque;
                }
            }
        }
        if (opaque < min_opaque) {
            std::fprintf(stderr, "Prop cell %u (%s) has too few opaque pixels (%u < %u)\n",
                         cell_idx, label, opaque, min_opaque);
            return false;
        }
        return true;
    };

    for (wope::u32 k = 0U; k < static_cast<wope::u32>(DestructiblePropKind::Count); ++k) {
        const auto kind = static_cast<DestructiblePropKind>(k);
        for (wope::u32 stage = 0U; stage < 4U; ++stage) {
            if (!check_prop_cell(destructible_prop_sprite_index(kind, stage), 20U,
                                 "destructible_stage")) {
                return 110;
            }
        }
    }
    if (!check_prop_cell(prop_index::kTorchFlicker, 20U, "torch_flicker") ||
        !check_prop_cell(prop_index::kScorchDecal, 20U, "scorch_decal") ||
        !check_prop_cell(prop_index::kAshDecal, 12U, "ash_decal") ||
        !check_prop_cell(prop_index::kEmberDecal, 12U, "ember_decal")) {
        return 111;
    }
    for (wope::u32 stage = 0U; stage < 4U; ++stage) {
        const wope::u32 min_px = (stage == 3U) ? 16U : 30U;
        if (!check_prop_cell(prop_index::kSmokeBase + stage, min_px, "smoke_ash_stage") ||
            !check_prop_cell(prop_index::kSmokeCrimsonBase + stage, min_px,
                             "smoke_crimson_stage")) {
            return 111;
        }
    }

    // 2. Verify arena prop slots: 14 torches + 26 gothic props = 40 total destructibles, all on
    // non-solid tiles, clear of spawn center, covering all 4 new prop kinds.
    const ArenaLayout arena = build_gothic_arena();
    if (arena.torch_slots.size() != kMaxTorches || arena.prop_slots.size() != kMaxDestructibleProps ||
        (arena.torch_slots.size() + arena.prop_slots.size()) < 30U) {
        std::fprintf(stderr, "Unexpected arena destructible counts (torches=%zu, props=%zu)\n",
                     arena.torch_slots.size(), arena.prop_slots.size());
        return 112;
    }
    std::array<wope::u32, static_cast<wope::usize>(DestructiblePropKind::Count)> slot_kind_counts{};
    for (const auto& ps : arena.prop_slots) {
        const wope::i32 tx = static_cast<wope::i32>(ps.pos.x / static_cast<wope::f32>(kTileSize));
        const wope::i32 ty = static_cast<wope::i32>(ps.pos.y / static_cast<wope::f32>(kTileSize));
        if (tx <= 0 || ty <= 0 || tx >= static_cast<wope::i32>(arena.width) - 1 ||
            ty >= static_cast<wope::i32>(arena.height) - 1) {
            std::fprintf(stderr, "Prop slot out of arena bounds (%d,%d)\n", tx, ty);
            return 113;
        }
        const wope::u16 tid =
            arena.tiles[static_cast<wope::usize>(ty) * arena.width + static_cast<wope::usize>(tx)];
        if (tid < arena.solid_flags.size() && arena.solid_flags[tid] != 0U) {
            std::fprintf(stderr, "Prop slot placed on solid tile (%d,%d)\n", tx, ty);
            return 114;
        }
        const wope::f32 dist_from_spawn =
            std::hypot(ps.pos.x - arena.player_spawn.x, ps.pos.y - arena.player_spawn.y);
        if (dist_from_spawn < 64.0F) {
            std::fprintf(stderr, "Prop slot too close to player spawn (%.1f px)\n",
                         static_cast<double>(dist_from_spawn));
            return 115;
        }
        ++slot_kind_counts[static_cast<wope::usize>(ps.kind)];
    }
    if (slot_kind_counts[static_cast<wope::usize>(DestructiblePropKind::WoodenCrate)] < 4U ||
        slot_kind_counts[static_cast<wope::usize>(DestructiblePropKind::CursedBarrel)] < 4U ||
        slot_kind_counts[static_cast<wope::usize>(DestructiblePropKind::BoneUrn)] < 4U ||
        slot_kind_counts[static_cast<wope::usize>(DestructiblePropKind::CrackedGravestone)] < 4U) {
        std::fprintf(stderr, "Missing destructible prop kind variety in arena layout\n");
        return 116;
    }

    auto make_clean_sim = [](wope::ecs::World& world, wope::EventBus& events, wope::u64 seed) {
        CrimsonSimulation sim(world.registry(), events);
        sim.initialize_world(seed);
        sim.start_new_run(HeroId::Hunter, seed);
        for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
            sim.grant_weapon_level(static_cast<WeaponType>(i), 0U);
        }
        sim.player().max_hp = 200.0F;
        sim.player().hp = 200.0F;
        sim.state().spawn_timer = 999.0F;
        sim.state().swarm_timer = 999.0F;
        return sim;
    };

    // 3. Initial run spawns >= 30 active destructibles spanning all 5 kinds.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 7001ULL);
        if (sim.active_destructible_count() < 30U) {
            std::fprintf(stderr, "Expected >= 30 active destructibles at start, got %u\n",
                         sim.active_destructible_count());
            return 117;
        }
        std::array<wope::u32, static_cast<wope::usize>(DestructiblePropKind::Count)> live_counts{};
        for (auto e : world.registry().view<DestructiblePropComponent>()) {
            ++live_counts[static_cast<wope::usize>(
                world.registry().get<DestructiblePropComponent>(e).kind)];
        }
        for (wope::u32 k = 0U; k < static_cast<wope::u32>(DestructiblePropKind::Count); ++k) {
            if (live_counts[k] == 0U) {
                std::fprintf(stderr, "DestructiblePropKind %u missing from initial spawn\n", k);
                return 118;
            }
        }
    }

    // 4. Progressive destruction animation (Intact -> Damaged -> Breaking -> Rubble -> Destroyed)
    // and lingering rising smoke plumes (~1.5-2.5s).
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 7002ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        const auto crate =
            sim.spawn_destructible(DestructiblePropKind::WoodenCrate, {pc.x + 48.0F, pc.y}, 99U);

        // Partial hit transitions to Damaged (cracked) state with hit flash & shake.
        sim.damage_destructible(crate, 9.0F);
        {
            const auto& dp = world.registry().get<DestructiblePropComponent>(crate);
            if (dp.lifecycle.stage != DestructibleState::Damaged ||
                dp.lifecycle.hit_flash_timer <= 0.0F || dp.lifecycle.shake_timer <= 0.0F ||
                sim.impact_flashes().empty()) {
                std::fprintf(stderr, "WoodenCrate did not enter Damaged state cleanly\n");
                return 119;
            }
        }

        // Lethal hit enters Breaking state (not instant delete!) + bursts + lingering smoke!
        sim.damage_destructible(crate, 20.0F);
        if (!world.registry().valid(crate)) {
            std::fprintf(stderr, "WoodenCrate popped out immediately instead of animating\n");
            return 120;
        }
        {
            const auto& dp = world.registry().get<DestructiblePropComponent>(crate);
            if (dp.lifecycle.stage != DestructibleState::Breaking || !dp.loot_spawned) {
                std::fprintf(stderr, "WoodenCrate did not enter Breaking state or spawn loot\n");
                return 121;
            }
            if (sim.radial_bursts().empty() || sim.pulse_rings().empty() ||
                sim.smoke_puffs().size() < 4U || sim.particles().empty()) {
                std::fprintf(stderr, "Destructible break missing layered VFX/smoke\n");
                return 122;
            }
        }

        // Verify smoke plumes rise upward over time and have lingering ~1.5-2.5s max_life.
        bool found_lingering_puff = false;
        wope::f32 avg_y_before = 0.0F;
        sim.smoke_puffs().for_each([&](const wope::fx::SmokePuff2D& sp) {
            avg_y_before += sp.pos.y;
            if (sp.max_life >= 1.50F && sp.max_life <= 2.55F) {
                found_lingering_puff = true;
            }
        });
        avg_y_before /= static_cast<wope::f32>(sim.smoke_puffs().size());
        if (!found_lingering_puff) {
            std::fprintf(stderr, "Destructible smoke puffs missing 1.5-2.5s lingering duration\n");
            return 123;
        }

        // Step ~0.50s -> transitions from Breaking to Rubble, smoke rises upward!
        for (int f = 0; f < 30; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }
        if (!world.registry().valid(crate) ||
            world.registry().get<DestructiblePropComponent>(crate).lifecycle.stage !=
                DestructibleState::Rubble) {
            std::fprintf(stderr, "WoodenCrate did not transition from Breaking to Rubble\n");
            return 124;
        }
        wope::f32 avg_y_after = 0.0F;
        sim.smoke_puffs().for_each([&](const wope::fx::SmokePuff2D& sp) { avg_y_after += sp.pos.y; });
        if (sim.smoke_puffs().empty() ||
            (avg_y_after / static_cast<wope::f32>(sim.smoke_puffs().size())) >= avg_y_before) {
            std::fprintf(stderr, "Smoke plume did not rise upward over time\n");
            return 125;
        }

        // Step past rubble duration (~2.1s) -> rubble entity cleans up cleanly.
        for (int f = 0; f < 130; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }
        if (world.registry().valid(crate)) {
            std::fprintf(stderr, "WoodenCrate rubble failed to clean up after duration\n");
            return 126;
        }
    }

    // 5. Explosive CursedBarrel deals AoE splash damage to nearby enemies and chains to props!
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 7003ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        const wope::Vec2 bpos{pc.x + 70.0F, pc.y};

        const auto barrel = sim.spawn_destructible(DestructiblePropKind::CursedBarrel, bpos, 98U);
        const auto urn =
            sim.spawn_destructible(DestructiblePropKind::BoneUrn, {bpos.x + 28.0F, bpos.y}, 97U);
        (void)sim.spawn_enemy(EnemyKind::Skeleton, {bpos.x - 24.0F, bpos.y});
        (void)sim.spawn_enemy(EnemyKind::Skeleton, {bpos.x, bpos.y + 26.0F});

        sim.damage_destructible(barrel, 30.0F);
        if (sim.state().kill_count < 2U) {
            std::fprintf(stderr,
                         "Explosive CursedBarrel failed to AoE-kill nearby Skeletons (kills=%u)\n",
                         sim.state().kill_count);
            return 127;
        }
        if (sim.explosions().empty() || sim.radial_bursts().empty() || sim.pulse_rings().empty() ||
            sim.smoke_puffs().size() < 6U) {
            std::fprintf(stderr, "Explosive CursedBarrel missing fireball/shockwave/smoke VFX\n");
            return 128;
        }
        if (!world.registry().valid(urn) ||
            world.registry().get<DestructiblePropComponent>(urn).lifecycle.stage !=
                DestructibleState::Breaking) {
            std::fprintf(stderr, "Explosive CursedBarrel failed to chain-break adjacent BoneUrn\n");
            return 129;
        }
    }

    // 6. Torch Brazier preserves loot drops and enters progressive destruction animation.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 7004ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 tpos{ptf.position.x + 48.0F, ptf.position.y + 8.0F};
        const auto torch = sim.spawn_torch(tpos, 0U);
        const wope::u32 gems_before = sim.active_gem_count();
        wope::u32 pickups_before = 0U;
        for ([[maybe_unused]] auto pk : world.registry().view<PickupComponent>()) {
            ++pickups_before;
        }

        sim.damage_destructible(torch, 25.0F);
        wope::u32 pickups_after = 0U;
        for ([[maybe_unused]] auto pk : world.registry().view<PickupComponent>()) {
            ++pickups_after;
        }
        if (!world.registry().valid(torch) ||
            world.registry().get<DestructiblePropComponent>(torch).lifecycle.stage !=
                DestructibleState::Breaking ||
            (pickups_after <= pickups_before && sim.active_gem_count() <= gems_before)) {
            std::fprintf(stderr, "TorchBrazier failed to break with animation and loot drop\n");
            return 130;
        }
    }

    // 7. 2D Visual SFX state: Danger Vignette (low HP + boss closing in) & Speedlines (dash +
    // level-up + boss dash).
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 7005ULL);

        // Healthy & no boss -> zero danger vignette.
        if (sim.compute_danger_vignette_intensity() > 0.01F) {
            std::fprintf(stderr, "Expected 0 danger vignette at full HP with no boss\n");
            return 131;
        }

        // Low player HP -> strong danger vignette.
        sim.player().hp = sim.player().max_hp * 0.15F;
        if (sim.compute_danger_vignette_intensity() < 0.50F) {
            std::fprintf(stderr, "Low HP failed to activate danger vignette\n");
            return 132;
        }

        // Restore HP and bring MiniBoss close -> boss proximity activates danger vignette!
        sim.player().hp = sim.player().max_hp;
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        (void)sim.spawn_enemy(EnemyKind::MiniBoss, {pc.x + 56.0F, pc.y});
        for (int f = 0; f < 18; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }
        if (sim.compute_danger_vignette_intensity() < 0.35F) {
            std::fprintf(stderr, "Closing MiniBoss failed to activate danger vignette (val=%.2f)\n",
                         static_cast<double>(sim.compute_danger_vignette_intensity()));
            return 133;
        }

        // Player Dash activates screen speedlines!
        sim.step(PlayerInputState{.move_dir = {1.0F, 0.0F}, .dash_pressed = true}, 1.0F / 60.0F);
        if (sim.compute_speedlines_state().intensity < 0.60F) {
            std::fprintf(stderr, "Player dash failed to activate screen speedlines\n");
            return 134;
        }

        // Level-Up draft activates golden speedlines!
        sim.grant_xp(sim.player().xp_to_next);
        if (sim.state().phase != GamePhase::LevelUp ||
            sim.compute_speedlines_state().intensity < 0.50F) {
            std::fprintf(stderr, "Level-up failed to activate speedlines\n");
            return 135;
        }
    }

    // 8. Headless rendering smoke check: exercise WorldFxRenderSystem (ground + world FX +
    // multi-stage smoke puffs + radial bursts + impact flashes) and render_ui_overlays
    // (draw_screen_speedlines + draw_screen_danger_vignette) without crash.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 7006ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};

        // Trigger active barrel explosion, gravestone break, low HP danger, and dash speedlines.
        const auto barrel =
            sim.spawn_destructible(DestructiblePropKind::CursedBarrel, {pc.x + 40.0F, pc.y}, 95U);
        const auto grave = sim.spawn_destructible(DestructiblePropKind::CrackedGravestone,
                                                  {pc.x - 40.0F, pc.y}, 94U);
        sim.damage_destructible(barrel, 40.0F);
        sim.damage_destructible(grave, 40.0F);
        sim.player().hp = sim.player().max_hp * 0.20F;
        sim.step(PlayerInputState{.move_dir = {1.0F, 0.0F}, .dash_pressed = true}, 1.0F / 60.0F);

        wope::Renderer dummy_renderer{};
        SpriteAtlasHandles empty_textures{};
        WorldFxRenderSystem fx_sys(dummy_renderer, sim, empty_textures, wope::TextureHandle{});
        const wope::components::WorldCanvasFrame frame =
            wope::components::compute_world_canvas_frame(
                pc, {static_cast<wope::f32>(kScreenWidth), static_cast<wope::f32>(kPlayfieldHeight)},
                1.0F);

        // Render across multiple smoke ages (0s -> 1.8s) to cover all 4 cutout smoke stages.
        for (int s = 0; s < 4; ++s) {
            fx_sys.set_clock(static_cast<wope::f32>(s) * 0.55F);
            fx_sys.render_ground(world.registry(), frame);
            fx_sys.update(world.registry(), 1.0F / 60.0F);
            render_hud_bar(dummy_renderer, sim, empty_textures, false);
            render_ui_overlays(dummy_renderer, sim, empty_textures,
                               static_cast<wope::f32>(s) * 0.55F, true);
            for (int f = 0; f < 30; ++f) {
                sim.step(PlayerInputState{}, 1.0F / 60.0F);
            }
        }
    }

    return 0;
}

int test_crimson_review_fix_regressions() {
    using namespace crimson_survivor;

    auto make_clean_sim = [](wope::ecs::World& world, wope::EventBus& events, wope::u64 seed) {
        CrimsonSimulation sim(world.registry(), events);
        sim.initialize_world(seed);
        sim.start_new_run(HeroId::Hunter, seed);
        for (wope::u32 i = 0U; i < static_cast<wope::u32>(WeaponType::Count); ++i) {
            sim.grant_weapon_level(static_cast<WeaponType>(i), 0U);
        }
        sim.player().max_hp = 500.0F;
        sim.player().hp = 500.0F;
        sim.state().spawn_timer = 999.0F;
        sim.state().swarm_timer = 999.0F;
        return sim;
    };

    // 1. Major #3: Piercing projectile hits a multi-HP CrackedGravestone & WoodenCrate only once
    // (does not drain pierce across consecutive ticks while overlapping).
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 8101ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};

        const auto grave = sim.spawn_destructible(DestructiblePropKind::CrackedGravestone,
                                                  {pc.x + 24.0F, pc.y}, 91U);
        const auto crate =
            sim.spawn_destructible(DestructiblePropKind::WoodenCrate, {pc.x + 56.0F, pc.y}, 92U);

        // Slow piercing bolt (120 px/s = 2 px/tick) traverses both props across ~10+ ticks each.
        const auto bolt = world.registry().create();
        world.registry().emplace<wope::components::TransformComponent>(
            bolt, wope::components::TransformComponent{
                      .position = {pc.x + 4.0F - 8.0F, pc.y - 8.0F, 0.0F}});
        world.registry().emplace<ProjectileComponent>(
            bolt, ProjectileComponent{
                      .source_weapon = WeaponType::MagicWand,
                      .velocity = {120.0F, 0.0F},
                      .damage = 8.0F,
                      .radius = 4.5F,
                      .knockback = 40.0F,
                      .lifetime = 1.5F,
                      .pierce_left = 3,
                      .evolved = false,
                  });

        for (int f = 0; f < 40; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }

        if (!world.registry().valid(bolt)) {
            std::fprintf(stderr, "Piercing bolt burned all pierce charges on multi-HP props\n");
            return 140;
        }
        const auto& proj = world.registry().get<ProjectileComponent>(bolt);
        const auto& gdp = world.registry().get<DestructiblePropComponent>(grave);
        const auto& cdp = world.registry().get<DestructiblePropComponent>(crate);
        if (proj.pierce_left != 1 || proj.last_hit != crate ||
            std::abs(gdp.lifecycle.hp - (gdp.lifecycle.max_hp - 8.0F)) > 0.01F ||
            std::abs(cdp.lifecycle.hp - (cdp.lifecycle.max_hp - 8.0F)) > 0.01F) {
            std::fprintf(stderr,
                         "Piercing projectile multi-hit prop (pierce=%d, grave_hp=%.1f, crate_hp=%.1f)\n",
                         proj.pierce_left, static_cast<double>(gdp.lifecycle.hp),
                         static_cast<double>(cdp.lifecycle.hp));
            return 141;
        }
    }

    // 2. Major #4: OrbitalBible respects orbital_hit_cd on multi-HP props (no 60 Hz melting).
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 8102ULL);
        sim.grant_weapon_level(WeaponType::OrbitalBible, 1U);
        sim.inventory().orbital_active_timer = 3.0F;
        sim.inventory().orbital_angle = 0.0F;

        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        // Orbit radius at Lv 1 is 36.0F; place CrackedGravestone (24 HP) right on angle ~0.
        const auto grave = sim.spawn_destructible(DestructiblePropKind::CrackedGravestone,
                                                  {pc.x + 36.0F, pc.y}, 93U);

        // Step 5 consecutive frames (~0.083s < 0.32s cooldown); Grimoire overlaps all 5 ticks.
        for (int f = 0; f < 5; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }

        if (!world.registry().valid(grave)) {
            std::fprintf(stderr, "OrbitalBible destroyed CrackedGravestone immediately\n");
            return 142;
        }
        const wope::f32 expected_dmg = 14.0F * sim.compute_player_stats().might_mult;
        const auto& dp = world.registry().get<DestructiblePropComponent>(grave);
        if (dp.lifecycle.stage != DestructibleState::Damaged ||
            dp.lifecycle.orbital_hit_cd <= 0.15F ||
            std::abs(dp.lifecycle.hp - (dp.lifecycle.max_hp - expected_dmg)) > 0.05F) {
            std::fprintf(stderr,
                         "OrbitalBible failed to enforce orbital_hit_cd on prop "
                         "(state=%u, hp=%.1f, cd=%.3f)\n",
                         static_cast<unsigned>(dp.lifecycle.stage),
                         static_cast<double>(dp.lifecycle.hp),
                         static_cast<double>(dp.lifecycle.orbital_hit_cd));
            return 143;
        }
    }

    // 3. Minor #6 & #7: Barrel-to-barrel chain detonation breaks both safely without infinite
    // recursion, does NOT attribute damage to WeaponType::Lightning, and suppresses barrel XP
    // loot if blast kills FinalBoss -> Victory.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 8103ULL);
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        const wope::Vec2 b1_pos{pc.x + 64.0F, pc.y};
        const wope::Vec2 b2_pos{pc.x + 88.0F, pc.y};

        const auto barrel1 =
            sim.spawn_destructible(DestructiblePropKind::CursedBarrel, b1_pos, 94U);
        const auto barrel2 =
            sim.spawn_destructible(DestructiblePropKind::CursedBarrel, b2_pos, 95U);
        (void)sim.spawn_enemy(EnemyKind::Skeleton, {b1_pos.x - 18.0F, b1_pos.y});
        (void)sim.spawn_enemy(EnemyKind::Skeleton, {b2_pos.x + 18.0F, b2_pos.y});

        sim.damage_destructible(barrel1, 30.0F);
        if (!world.registry().valid(barrel1) || !world.registry().valid(barrel2) ||
            world.registry().get<DestructiblePropComponent>(barrel1).lifecycle.stage !=
                DestructibleState::Breaking ||
            world.registry().get<DestructiblePropComponent>(barrel2).lifecycle.stage !=
                DestructibleState::Breaking) {
            std::fprintf(stderr, "Barrel-to-barrel chain did not break both barrels cleanly\n");
            return 144;
        }
        if (sim.state().kill_count < 2U) {
            std::fprintf(stderr, "Chained barrels did not kill nearby enemies (kills=%u)\n",
                         sim.state().kill_count);
            return 145;
        }
        const wope::u64 lightning_dmg =
            sim.state().weapon_damage[static_cast<wope::usize>(WeaponType::Lightning)];
        if (lightning_dmg != 0ULL) {
            std::fprintf(stderr,
                         "CursedBarrel blast erroneously attributed %llu dmg to Lightning\n",
                         static_cast<unsigned long long>(lightning_dmg));
            return 146;
        }

        // Victory guard: barrel killing FinalBoss must transition to Victory and NOT spawn loot.
        const auto boss_ent = sim.spawn_enemy(EnemyKind::FinalBoss, {pc.x - 64.0F, pc.y});
        world.registry().get<EnemyComponent>(boss_ent).hp = 10.0F;
        sim.state().final_boss_spawned = true;
        sim.state().final_boss_entity = boss_ent;
        const auto boss_barrel =
            sim.spawn_destructible(DestructiblePropKind::CursedBarrel, {pc.x - 48.0F, pc.y}, 96U);
        const wope::u32 gems_before = sim.active_gem_count();

        sim.damage_destructible(boss_barrel, 30.0F);
        if (sim.state().phase != GamePhase::Victory || !sim.state().final_boss_defeated) {
            std::fprintf(stderr, "CursedBarrel killing FinalBoss did not trigger Victory\n");
            return 147;
        }
        if (sim.active_gem_count() != gems_before) {
            std::fprintf(stderr, "CursedBarrel spawned XP loot after Victory transition\n");
            return 148;
        }
    }

    // 4. Prop/torch respawn after Rubble cleanup & start_new_run transient VFX reset.
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 8104ULL);

        // Break enough torches (< 10) and non-torch props (< 22) so respawn thresholds trigger.
        std::vector<entt::entity> torches_to_break{};
        std::vector<entt::entity> props_to_break{};
        for (auto e : world.registry().view<DestructiblePropComponent>()) {
            const auto& dp = world.registry().get<DestructiblePropComponent>(e);
            if (dp.is_torch_slot && torches_to_break.size() < 3U) {
                torches_to_break.push_back(e);
            } else if (!dp.is_torch_slot && dp.kind != DestructiblePropKind::CursedBarrel &&
                       props_to_break.size() < 6U) {
                props_to_break.push_back(e);
            }
        }
        for (auto e : torches_to_break) {
            sim.damage_destructible(e, 50.0F);
        }
        for (auto e : props_to_break) {
            sim.damage_destructible(e, 50.0F);
        }

        // Step past Breaking (~0.44s) + Rubble (~2.30s) cleanup (~3.2s total).
        sim.state().torch_respawn_timer = 99.0F;
        sim.state().prop_respawn_timer = 99.0F;
        for (int f = 0; f < 195; ++f) {
            sim.step(PlayerInputState{}, 1.0F / 60.0F);
        }

        auto count_live = [&](bool torch_only) -> wope::u32 {
            wope::u32 n = 0U;
            for (auto e : world.registry().view<DestructiblePropComponent>()) {
                const auto& dp = world.registry().get<DestructiblePropComponent>(e);
                if (dp.is_torch_slot == torch_only &&
                    (dp.lifecycle.stage == DestructibleState::Intact ||
                     dp.lifecycle.stage == DestructibleState::Damaged)) {
                    ++n;
                }
            }
            return n;
        };

        const wope::u32 torches_before = count_live(true);
        const wope::u32 props_before = count_live(false);

        // Trigger both respawn timers.
        sim.state().torch_respawn_timer = 0.01F;
        sim.state().prop_respawn_timer = 0.01F;
        sim.step(PlayerInputState{}, 1.0F / 60.0F);
        sim.step(PlayerInputState{}, 1.0F / 60.0F);

        if (count_live(true) != torches_before + 1U || count_live(false) != props_before + 1U) {
            std::fprintf(stderr,
                         "Prop/torch respawn failed after rubble cleanup "
                         "(torches %u->%u, props %u->%u)\n",
                         torches_before, count_live(true), props_before, count_live(false));
            return 149;
        }

        // Populate transient VFX then verify start_new_run clears all of them cleanly.
        const auto& ptf =
            world.registry().get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
        const auto barrel =
            sim.spawn_destructible(DestructiblePropKind::CursedBarrel, {pc.x + 30.0F, pc.y}, 97U);
        (void)sim.spawn_enemy(EnemyKind::Skeleton, {pc.x + 20.0F, pc.y});
        sim.damage_destructible(barrel, 50.0F);
        sim.step(PlayerInputState{.move_dir = {1.0F, 0.0F}, .dash_pressed = true}, 1.0F / 60.0F);

        if (sim.smoke_puffs().empty() || sim.impact_flashes().empty() ||
            sim.radial_bursts().empty() || sim.pulse_rings().empty() || sim.explosions().empty() ||
            sim.particles().empty()) {
            std::fprintf(stderr, "Expected transient VFX to be populated before start_new_run\n");
            return 150;
        }

        sim.start_new_run(HeroId::Arcanist, 8105ULL);
        if (!sim.smoke_puffs().empty() || !sim.crimson_smoke_puffs().empty() ||
            !sim.impact_flashes().empty() || !sim.radial_bursts().empty() ||
            !sim.pulse_rings().empty() || !sim.explosions().empty() || !sim.slash_fx().empty() ||
            !sim.lightning_fx().empty() || !sim.dash_telegraphs().empty() ||
            !sim.particles().empty() || !sim.floating_text().empty() ||
            sim.state().speedlines.active() || sim.state().boss_danger.active() ||
            sim.state().lightning_flash_timer > 0.0F || sim.state().impact_flash_timer > 0.0F) {
            std::fprintf(stderr, "start_new_run failed to clear all transient VFX buffers\n");
            return 151;
        }
    }

    // 5. Major #2: Doomed player projectiles queued earlier in update_projectiles() must still be
    //    destroyed even when another projectile kills FinalBoss in the same tick (no
    //    scratch_doomed_ re-entrant aliasing with destroy_all_with<EnemyProjectileComponent>).
    {
        wope::ecs::World world{};
        wope::EventBus events{};
        auto sim = make_clean_sim(world, events, 8106ULL);
        auto& reg = world.registry();
        const auto& ptf = reg.get<wope::components::TransformComponent>(sim.player_entity());
        const wope::Vec2 pc{ptf.position.x + 8.0F, ptf.position.y + 8.0F};

        const wope::Vec2 boss_pos{pc.x + 48.0F, pc.y};
        const auto boss_ent = sim.spawn_enemy(EnemyKind::FinalBoss, boss_pos);
        reg.get<EnemyComponent>(boss_ent).hp = 10.0F;
        sim.state().final_boss_spawned = true;
        sim.state().final_boss_entity = boss_ent;

        // Spawn an enemy orb so destroy_all_with<EnemyProjectileComponent> actively destroys work.
        const auto enemy_orb = reg.create();
        reg.emplace<wope::components::TransformComponent>(
            enemy_orb, wope::components::TransformComponent{
                           .position = {pc.x - 40.0F, pc.y - 4.0F, 0.0F},
                       });
        reg.emplace<EnemyProjectileComponent>(enemy_orb, EnemyProjectileComponent{
                                                             .velocity = {-20.0F, 0.0F},
                                                             .damage = 10.0F,
                                                             .radius = 4.0F,
                                                             .lifetime = 3.0F,
                                                             .from_boss = true,
                                                         });

        // Flank the boss-killing projectile with two doomed player projectiles (expired + wall hit)
        // so one is guaranteed to be pushed into scratch_doomed_ BEFORE killer_proj regardless of
        // EnTT view iteration order.
        const auto spawn_player_proj = [&](wope::Vec2 center, wope::f32 lifetime,
                                           wope::f32 damage) -> entt::entity {
            const auto e = reg.create();
            reg.emplace<wope::components::TransformComponent>(
                e, wope::components::TransformComponent{
                       .position = {center.x - 8.0F, center.y - 8.0F, 0.0F},
                   });
            reg.emplace<ProjectileComponent>(e, ProjectileComponent{
                                                    .source_weapon = WeaponType::MagicWand,
                                                    .velocity = {0.0F, 0.0F},
                                                    .damage = damage,
                                                    .radius = 8.0F,
                                                    .knockback = 0.0F,
                                                    .lifetime = lifetime,
                                                    .pierce_left = 1,
                                                    .evolved = false,
                                                });
            return e;
        };

        const auto doomed_expired = spawn_player_proj({pc.x - 64.0F, pc.y}, 0.005F, 1.0F);
        const auto killer_proj = spawn_player_proj(boss_pos, 1.0F, 50.0F);
        // Perimeter tile (0, 0) is solid WallFence.
        const auto doomed_wall = spawn_player_proj({8.0F, 8.0F}, 1.0F, 1.0F);

        sim.step(PlayerInputState{}, 1.0F / 60.0F);

        if (sim.state().phase != GamePhase::Victory || !sim.state().final_boss_defeated) {
            std::fprintf(stderr, "Projectile killing FinalBoss did not trigger Victory\n");
            return 152;
        }
        if (reg.valid(enemy_orb)) {
            std::fprintf(stderr, "FinalBoss death did not purge enemy projectile orb\n");
            return 153;
        }
        if (reg.valid(doomed_expired) || reg.valid(doomed_wall) || reg.valid(killer_proj)) {
            std::fprintf(
                stderr,
                "FinalBoss kill leaked doomed player projectile(s) via scratch_doomed_ aliasing "
                "(expired=%d wall=%d killer=%d)\n",
                reg.valid(doomed_expired) ? 1 : 0, reg.valid(doomed_wall) ? 1 : 0,
                reg.valid(killer_proj) ? 1 : 0);
            return 154;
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
    if (const int r = test_destructible_props_smoke_and_vfx(); r != 0) {
        return r;
    }
    if (const int r = test_crimson_review_fix_regressions(); r != 0) {
        return r;
    }
    std::printf("wope_crimson_survivor_test: ALL CHECKS PASSED\n");
    return 0;
}
