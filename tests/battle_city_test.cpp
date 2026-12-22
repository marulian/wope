#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "bc_art.hpp"
#include "bc_components.hpp"
#include "bc_simulation.hpp"
#include "bc_stages.hpp"
#include "bc_systems.hpp"
#include "bc_types.hpp"
#include "wope/wope.hpp"

namespace {

[[nodiscard]] bool is_cutout_rgba(const std::vector<wope::u8>& px, wope::usize expected_bytes) {
    if (px.size() != expected_bytes) {
        return false;
    }
    bool saw_transparent = false;
    bool saw_opaque = false;
    for (wope::usize i = 3U; i < px.size(); i += 4U) {
        if (px[i] == 0U) {
            saw_transparent = true;
        } else if (px[i] == 255U) {
            saw_opaque = true;
        } else {
            return false;
        }
    }
    return saw_transparent && saw_opaque;
}

[[nodiscard]] wope::PlayerInputFrame make_test_tank_input(wope::u32 slot, wope::u32 tick) {
    wope::PlayerInputFrame frame{};
    const wope::u32 phase = (tick + slot * 29U) % 160U;
    if (phase < 70U) {
        frame.move_y = -127;
    } else if (phase < 105U) {
        // Steer outward away from the Eagle HQ at x=96..112.
        frame.move_x = (slot % 2U == 0U) ? -127 : 127;
    } else if (phase < 140U) {
        frame.move_y = -127;
    } else {
        frame.move_x = (slot % 2U == 0U) ? 127 : -127;
    }
    if (phase < 140U && ((tick + slot * 13U) % 18U) < 4U) {
        frame.buttons = battle_city::kInputBtnFire;
    }
    return frame;
}

int test_stages_and_art() {
    const auto solid = battle_city::build_battle_city_solid_flags();
    for (wope::u32 s = 0U; s < battle_city::kStageCount; ++s) {
        const auto stage = battle_city::load_stage(s);
        if (stage.name == nullptr || stage.tiles.size() != battle_city::kGridSize * battle_city::kGridSize ||
            stage.enemy_wave.empty()) {
            std::fprintf(stderr, "Stage %u invalid dimensions/wave\n", s);
            return 10;
        }
        // All 4 player spawn pads must be clear of solid tiles.
        for (wope::u32 p = 0U; p < battle_city::kMaxPlayers; ++p) {
            const wope::Vec2 pad = battle_city::player_spawn_pos(p);
            const wope::u32 tx = static_cast<wope::u32>(pad.x / 8.0F);
            const wope::u32 ty = static_cast<wope::u32>(pad.y / 8.0F);
            for (wope::u32 dy = 0U; dy < 2U; ++dy) {
                for (wope::u32 dx = 0U; dx < 2U; ++dx) {
                    const wope::usize idx = static_cast<wope::usize>(ty + dy) * battle_city::kGridSize +
                                            static_cast<wope::usize>(tx + dx);
                    const wope::u16 tile = stage.tiles[idx];
                    if (tile < solid.size() && solid[tile] != 0U) {
                        std::fprintf(stderr, "Stage %u P%u spawn pad blocked at (%u,%u)\n", s,
                                     p + 1U, tx + dx, ty + dy);
                        return 11;
                    }
                }
            }
        }
    }

    const auto tileset = battle_city::build_tileset_rgba();
    const wope::usize tileset_bytes = static_cast<wope::usize>(battle_city::kTilesetWidth) *
                                      static_cast<wope::usize>(battle_city::kTilesetHeight) * 4U;
    if (tileset.size() != tileset_bytes) {
        return 12;
    }

    if (!is_cutout_rgba(battle_city::build_tank_sheet_rgba(),
                        static_cast<wope::usize>(battle_city::kTankSheetWidth) *
                            static_cast<wope::usize>(battle_city::kTankSheetHeight) * 4U)) {
        return 13;
    }
    if (!is_cutout_rgba(battle_city::build_forest_tile_rgba(),
                        static_cast<wope::usize>(battle_city::kSubTileSize) *
                            static_cast<wope::usize>(battle_city::kSubTileSize) * 4U)) {
        return 14;
    }
    if (!is_cutout_rgba(battle_city::build_eagle_sheet_rgba(),
                        static_cast<wope::usize>(battle_city::kEagleSheetWidth) *
                            static_cast<wope::usize>(battle_city::kEagleSheetHeight) * 4U)) {
        return 15;
    }
    if (!is_cutout_rgba(battle_city::build_bullet_sheet_rgba(),
                        static_cast<wope::usize>(battle_city::kBulletSheetWidth) *
                            static_cast<wope::usize>(battle_city::kBulletSheetHeight) * 4U)) {
        return 16;
    }
    if (!is_cutout_rgba(battle_city::build_explosion_sheet_rgba(),
                        static_cast<wope::usize>(battle_city::kExplosionSheetWidth) *
                            static_cast<wope::usize>(battle_city::kExplosionSheetHeight) * 4U)) {
        return 17;
    }
    if (!is_cutout_rgba(battle_city::build_spawn_star_sheet_rgba(),
                        static_cast<wope::usize>(battle_city::kSpawnStarSheetWidth) *
                            static_cast<wope::usize>(battle_city::kSpawnStarSheetHeight) * 4U)) {
        return 18;
    }
    if (!is_cutout_rgba(battle_city::build_shield_sheet_rgba(),
                        static_cast<wope::usize>(battle_city::kShieldSheetWidth) *
                            static_cast<wope::usize>(battle_city::kShieldSheetHeight) * 4U)) {
        return 19;
    }
    const auto powerups = battle_city::build_powerup_sheet_rgba();
    const wope::usize powerup_bytes = static_cast<wope::usize>(battle_city::kPowerUpSheetWidth) *
                                      static_cast<wope::usize>(battle_city::kPowerUpSheetHeight) *
                                      4U;
    if (powerups.size() != powerup_bytes) {
        return 20;
    }
    bool pu_opaque = false;
    for (wope::usize i = 3U; i < powerups.size(); i += 4U) {
        if (powerups[i] == 255U) {
            pu_opaque = true;
        } else if (powerups[i] != 0U) {
            return 20;
        }
    }
    if (!pu_opaque) {
        return 20;
    }
    if (!is_cutout_rgba(battle_city::build_hud_icons_rgba(),
                        static_cast<wope::usize>(battle_city::kHudIconWidth) *
                            static_cast<wope::usize>(battle_city::kHudIconHeight) * 4U)) {
        return 21;
    }
    return 0;
}

int test_seed_encoding() {
    const wope::u64 upper = 0xCAFEBABE12345600ULL;
    for (wope::u32 s = 0U; s < battle_city::kStageCount; ++s) {
        const wope::u64 seed = battle_city::encode_match_seed(s, upper);
        if (battle_city::decode_match_stage(seed) != s) {
            return 30;
        }
        if ((seed & ~0xFFULL) != (upper & ~0xFFULL)) {
            return 31;
        }
    }
    if (battle_city::decode_match_stage(0x00FFULL) != 0U) {
        return 32;
    }
    return 0;
}

int test_simulation_snapshot_determinism() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<battle_city::BattleStateComponent>(state_e);

    battle_city::BattleCitySimulation sim{reg};
    sim.reset_match(
        battle_city::BattleCitySimConfig{
            .stage_index = 0U,
            .match_seed = battle_city::encode_match_seed(0U, 0x1122334455667700ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = battle_city::GamePhase::StageIntro,
        },
        state_e);

    // Advance past StageIntro (~84 ticks) and spawn stars (~40 ticks) into active combat.
    for (wope::u32 tick = 0U; tick < 200U; ++tick) {
        const std::array<wope::PlayerInputFrame, 2> frame = {
            make_test_tank_input(0U, tick),
            make_test_tank_input(1U, tick),
        };
        sim.advance_tick(tick, frame);
    }

    const auto& st = reg.get<battle_city::BattleStateComponent>(state_e);
    if (st.phase != battle_city::GamePhase::Playing || st.enemies_spawned_count == 0U) {
        std::fprintf(stderr, "Expected active combat at tick 200 (phase=%u spawned=%u)\n",
                     static_cast<unsigned>(st.phase), st.enemies_spawned_count);
        return 40;
    }

    std::vector<wope::u8> snap{};
    wope::net::ByteWriter writer{snap};
    sim.save_state(writer);
    const wope::u64 h1 = wope::net::compute_simulation_hash(sim);

    for (wope::u32 tick = 200U; tick < 320U; ++tick) {
        const std::array<wope::PlayerInputFrame, 2> frame = {
            make_test_tank_input(0U, tick),
            make_test_tank_input(1U, tick),
        };
        sim.advance_tick(tick, frame);
    }
    const wope::u64 h2 = wope::net::compute_simulation_hash(sim);
    if (h2 == h1) {
        return 41;
    }

    // A truncated snapshot must fail without partially mutating live simulation state.
    const wope::u64 h_before_bad_load = h2;
    std::vector<wope::u8> truncated_snap(snap.begin(), snap.begin() + 32);
    wope::net::ByteReader bad_reader{truncated_snap};
    if (sim.load_state(bad_reader)) {
        std::fprintf(stderr, "Truncated snapshot unexpectedly succeeded\n");
        return 45;
    }
    if (wope::net::compute_simulation_hash(sim) != h_before_bad_load) {
        std::fprintf(stderr, "Failed load_state partially mutated simulation state\n");
        return 46;
    }

    wope::net::ByteReader reader{snap};
    if (!sim.load_state(reader)) {
        return 42;
    }
    if (wope::net::compute_simulation_hash(sim) != h1) {
        std::fprintf(stderr, "Snapshot restore hash mismatch\n");
        return 43;
    }

    for (wope::u32 tick = 200U; tick < 320U; ++tick) {
        const std::array<wope::PlayerInputFrame, 2> frame = {
            make_test_tank_input(0U, tick),
            make_test_tank_input(1U, tick),
        };
        sim.advance_tick(tick, frame);
    }
    if (wope::net::compute_simulation_hash(sim) != h2) {
        std::fprintf(stderr, "Post-restore replay hash mismatch\n");
        return 44;
    }
    return 0;
}

int test_rollback_across_stage_transition() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<battle_city::BattleStateComponent>(state_e);

    battle_city::BattleCitySimulation sim{reg};
    sim.reset_match(
        battle_city::BattleCitySimConfig{
            .stage_index = 0U,
            .match_seed = battle_city::encode_match_seed(0U, 0xABCDEF1234567800ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = battle_city::GamePhase::Playing,
        },
        state_e);

    auto& st = reg.get<battle_city::BattleStateComponent>(state_e);
    // Modify a brick tile in Stage 1 and arm StageClear about to transition to Stage 2.
    auto& map_before = reg.get<wope::components::TilemapComponent>(st.tilemap_entity);
    map_before.tiles[2U] = static_cast<wope::u16>(battle_city::TileType::Empty);
    const wope::usize stage1_forest_count = reg.view<battle_city::ForestTileComponent>().size();
    st.phase = battle_city::GamePhase::StageClear;
    st.phase_timer = 0.05F;

    std::vector<wope::u8> snap_stage1{};
    wope::net::ByteWriter writer{snap_stage1};
    sim.save_state(writer);
    const wope::u64 h_stage1 = wope::net::compute_simulation_hash(sim);

    const std::array<wope::PlayerInputFrame, 2> empty_inputs{};
    for (wope::u32 tick = 0U; tick < 15U; ++tick) {
        sim.advance_tick(tick, empty_inputs);
    }

    const auto& st_after = reg.get<battle_city::BattleStateComponent>(state_e);
    if (st_after.stage_index != 1U) {
        std::fprintf(stderr, "Expected transition to stage 1, got %u\n", st_after.stage_index);
        return 50;
    }
    const wope::u64 h_stage2 = wope::net::compute_simulation_hash(sim);

    // Restore back across the stage boundary into Stage 1.
    wope::net::ByteReader reader{snap_stage1};
    if (!sim.load_state(reader)) {
        return 51;
    }
    const auto& st_restored = reg.get<battle_city::BattleStateComponent>(state_e);
    const auto& map_restored =
        reg.get<wope::components::TilemapComponent>(st_restored.tilemap_entity);
    const wope::usize restored_forest_count = reg.view<battle_city::ForestTileComponent>().size();
    if (st_restored.stage_index != 0U ||
        map_restored.tiles[2U] != static_cast<wope::u16>(battle_city::TileType::Empty) ||
        restored_forest_count != stage1_forest_count ||
        wope::net::compute_simulation_hash(sim) != h_stage1) {
        std::fprintf(stderr, "Stage rollback did not cleanly restore Stage 1 state\n");
        return 52;
    }

    // Re-advance across the stage transition and confirm identical Stage 2 hash.
    for (wope::u32 tick = 0U; tick < 15U; ++tick) {
        sim.advance_tick(tick, empty_inputs);
    }
    if (reg.get<battle_city::BattleStateComponent>(state_e).stage_index != 1U ||
        wope::net::compute_simulation_hash(sim) != h_stage2) {
        std::fprintf(stderr, "Re-advancing across stage transition produced different hash\n");
        return 53;
    }
    return 0;
}

int test_multiplayer_rollback_zero_desync() {
    constexpr wope::u32 kPeerCount = 3U;
    constexpr wope::u32 kTargetTicks = 600U;
    const std::array<wope::net::PeerId, kPeerCount> peer_ids = {10U, 20U, 30U};

    wope::net::LoopbackNetwork net{wope::net::SimulatedLinkConfig{
        .base_latency_ms = 60U,
        .jitter_ms = 20U,
        .packet_loss_rate = 0.12F,
        .rng_seed = 0xBC51A1DEULL,
    }};

    const wope::net::SessionConfig sess_cfg{
        .max_players = battle_city::kMaxPlayers,
        .input_delay = 2U,
        .max_rollback_frames = 12U,
        .checksum_interval = 30U,
        .heartbeat_interval_s = 0.5F,
        .disconnect_timeout_s = 8.0F,
    };

    std::array<std::unique_ptr<wope::net::LoopbackTransport>, kPeerCount> transports{};
    std::array<std::unique_ptr<wope::net::SessionManager>, kPeerCount> sessions{};
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        transports[p] = std::make_unique<wope::net::LoopbackTransport>(net, peer_ids[p]);
        sessions[p] = std::make_unique<wope::net::SessionManager>(*transports[p], sess_cfg);
    }

    if (!sessions[0]->create_room("BCMP")) {
        return 60;
    }
    if (!sessions[1]->join_room(peer_ids[0], "BCMP") ||
        !sessions[2]->join_room(peer_ids[0], "BCMP")) {
        return 61;
    }

    for (wope::u32 step = 0U; step < 300U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->state() == wope::net::SessionState::Lobby &&
            sessions[1]->state() == wope::net::SessionState::Lobby &&
            sessions[2]->state() == wope::net::SessionState::Lobby &&
            sessions[0]->occupied_count() == kPeerCount) {
            break;
        }
    }
    if (sessions[0]->occupied_count() != kPeerCount) {
        return 62;
    }

    // Live stage sync from host -> guests.
    sessions[0]->set_lobby_stage(1U);
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        sessions[p]->set_local_ready(true);
    }
    for (wope::u32 step = 0U; step < 300U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->all_ready() && sessions[1]->stage_id() == 1U &&
            sessions[2]->stage_id() == 1U) {
            break;
        }
    }
    if (!sessions[0]->all_ready() || sessions[1]->stage_id() != 1U ||
        sessions[2]->stage_id() != 1U) {
        return 63;
    }

    const wope::u64 match_seed = battle_city::encode_match_seed(1U, 0xBC20260000ULL);
    if (!sessions[0]->start_match(match_seed)) {
        return 64;
    }

    for (wope::u32 step = 0U; step < 300U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->state() == wope::net::SessionState::InGame &&
            sessions[1]->state() == wope::net::SessionState::InGame &&
            sessions[2]->state() == wope::net::SessionState::InGame) {
            break;
        }
    }
    if (sessions[0]->state() != wope::net::SessionState::InGame ||
        sessions[1]->state() != wope::net::SessionState::InGame ||
        sessions[2]->state() != wope::net::SessionState::InGame) {
        return 65;
    }

    struct PeerRig {
        wope::ecs::World world{};
        entt::entity state_e{entt::null};
        std::unique_ptr<battle_city::BattleCitySimulation> sim{};
        std::unique_ptr<wope::net::RollbackSession> rb{};
    };

    std::array<std::unique_ptr<PeerRig>, kPeerCount> rigs{};
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        const wope::net::RollbackConfig rb_cfg = sessions[p]->build_rollback_config();
        const wope::u64 peer_seed = sessions[p]->match_seed();
        const wope::u32 sid = sessions[p]->stage_id();

        auto rig = std::make_unique<PeerRig>();
        rig->state_e = rig->world.create_entity();
        rig->world.registry().emplace<battle_city::BattleStateComponent>(rig->state_e);
        rig->sim = std::make_unique<battle_city::BattleCitySimulation>(rig->world.registry());
        rig->sim->reset_match(
            battle_city::BattleCitySimConfig{
                .stage_index = sid,
                .match_seed = peer_seed,
                .is_multiplayer = true,
                .human_count = rb_cfg.player_count,
                .local_player_slot = rb_cfg.local_player_index,
                .start_phase = battle_city::GamePhase::StageIntro,
            },
            rig->state_e);
        rig->rb = std::make_unique<wope::net::RollbackSession>(*rig->sim, *transports[p], rb_cfg);
        rigs[p] = std::move(rig);
    }

    for (wope::u32 iter = 0U; iter < 2400U; ++iter) {
        net.advance_time_ms(16U);
        bool all_done = true;
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            if (iter < 30U) {
                sessions[p]->update(0.016F);
            }
            const wope::u32 cur = rigs[p]->rb->stats().current_tick;
            if (cur < kTargetTicks) {
                all_done = false;
                (void)rigs[p]->rb->advance_frame(make_test_tank_input(p, cur));
            } else {
                rigs[p]->rb->poll_network();
            }
        }
        if (all_done) {
            break;
        }
    }

    for (wope::u32 flush = 0U; flush < 40U; ++flush) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            rigs[p]->rb->poll_network();
        }
    }

    wope::u32 total_rollbacks = 0U;
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        const auto& st = rigs[p]->rb->stats();
        total_rollbacks += st.rollback_count;
        if (st.current_tick != kTargetTicks) {
            std::fprintf(stderr, "Peer %u stalled at tick %u\n", p, st.current_tick);
            return 66;
        }
        if (st.desync_count != 0U) {
            std::fprintf(stderr, "Peer %u detected %u desyncs\n", p, st.desync_count);
            return 67;
        }
    }
    if (total_rollbacks == 0U) {
        std::fprintf(stderr, "Expected rollbacks under 60ms latency + 12%% loss\n");
        return 68;
    }

    const wope::u64 h0 = wope::net::compute_simulation_hash(*rigs[0]->sim);
    const wope::u64 h1 = wope::net::compute_simulation_hash(*rigs[1]->sim);
    const wope::u64 h2 = wope::net::compute_simulation_hash(*rigs[2]->sim);
    if (h0 != h1 || h0 != h2) {
        std::fprintf(stderr, "Final hash mismatch: %llu vs %llu vs %llu\n",
                     static_cast<unsigned long long>(h0), static_cast<unsigned long long>(h1),
                     static_cast<unsigned long long>(h2));
        return 69;
    }
    return 0;
}

int test_multiplayer_disconnect_ai_takeover() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<battle_city::BattleStateComponent>(state_e);

    battle_city::BattleCitySimulation sim{reg};
    sim.reset_match(
        battle_city::BattleCitySimConfig{
            .stage_index = 0U,
            .match_seed = battle_city::encode_match_seed(0U, 0x2233445500ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = battle_city::GamePhase::Playing,
        },
        state_e);

    // Advance directly until initial player spawn stars materialize before creating RollbackSession
    // (otherwise a silent remote peer stalls RollbackSession at max_rollback_frames=12).
    const std::array<wope::PlayerInputFrame, 2> idle_inputs{};
    for (wope::u32 i = 0U; i < 45U; ++i) {
        sim.advance_tick(i, idle_inputs);
    }
    const auto& st_before = reg.get<battle_city::BattleStateComponent>(state_e);
    const entt::entity p2_before = st_before.player_entities[1];
    if (p2_before == entt::null || !reg.valid(p2_before)) {
        return 70;
    }
    const wope::Vec3 pos_before = reg.get<wope::components::TransformComponent>(p2_before).position;

    wope::net::WebTransport tp{10U};
    wope::net::RollbackConfig rcfg{};
    rcfg.player_count = 2U;
    rcfg.local_player_index = 0U;
    rcfg.player_peers = {10U, 20U};
    rcfg.host_peer = 10U;
    rcfg.disconnect_timeout_s = 5.0F;
    wope::net::RollbackSession rb{sim, tp, rcfg};

    std::vector<wope::u8> lv_wire{};
    wope::net::encode_leave_room(wope::net::LeaveRoomPacket{.player_slot = 1U}, lv_wire);
    tp.inject_incoming_packet(20U, lv_wire);

    for (wope::u32 i = 0U; i < 60U; ++i) {
        (void)rb.advance_frame(make_test_tank_input(0U, i), 1.0F / 60.0F);
    }

    if (rb.stats().current_tick != 60U || rb.stats().stall_frames != 0U) {
        return 71;
    }
    if ((rb.stats().disconnected_mask & 2U) == 0U) {
        return 72;
    }
    const auto& st_after = reg.get<battle_city::BattleStateComponent>(state_e);
    if (!st_after.player_autopilot[1]) {
        return 73;
    }
    const entt::entity p2_after = st_after.player_entities[1];
    if (p2_after != entt::null && reg.valid(p2_after)) {
        const wope::Vec3 pos_after = reg.get<wope::components::TransformComponent>(p2_after).position;
        if (std::abs(pos_after.x - pos_before.x) < 1.0F &&
            std::abs(pos_after.y - pos_before.y) < 1.0F) {
            std::fprintf(stderr, "Disconnected P2 tank did not move under autopilot\n");
            return 74;
        }
    }
    return 0;
}

int test_online_controller_rematch_flow() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<battle_city::BattleStateComponent>(state_e);

    battle_city::BattleCitySimulation sim{reg};
    wope::net::WebTransport tp{100U};

    bool saw_start = false;
    bool saw_rematch_lobby = false;
    wope::net::OnlineController online{
        tp,
        sim,
        wope::net::SessionConfig{
            .max_players = battle_city::kMaxPlayers,
            .input_delay = 2U,
            .max_rollback_frames = 12U,
            .checksum_interval = 30U,
        },
        wope::net::OnlineCallbacks{
            .on_enter_lobby = [&](wope::u32 stage_id, wope::u32, bool is_rematch) {
                if (is_rematch) {
                    saw_rematch_lobby = (stage_id == 2U);
                }
                sim.reset_match(
                    battle_city::BattleCitySimConfig{
                        .stage_index = stage_id,
                        .is_multiplayer = true,
                        .human_count = 1U,
                        .local_player_slot = 0U,
                        .start_phase = battle_city::GamePhase::MultiplayerLobby,
                    },
                    state_e);
            },
            .on_stage_changed = [&](wope::u32 stage_id, wope::u32) {
                reg.get<battle_city::BattleStateComponent>(state_e).stage_index = stage_id;
            },
            .on_start_match = [&](const wope::net::OnlineMatchInfo& match) {
                saw_start = true;
                sim.reset_match(
                    battle_city::BattleCitySimConfig{
                        .stage_index = match.stage_id,
                        .match_seed = match.match_seed,
                        .is_multiplayer = true,
                        .human_count = match.rollback_config.player_count,
                        .local_player_slot = match.rollback_config.local_player_index,
                        .start_phase = battle_city::GamePhase::StageIntro,
                    },
                    state_e);
            },
        }};

    if (!online.host_room("TANK", 0U)) {
        return 80;
    }
    online.select_stage(2U);
    if (online.stage_id() != 2U) {
        return 81;
    }
    if (!online.start_match(battle_city::encode_match_seed(2U, 0x99887700ULL))) {
        return 82;
    }
    online.update(0.016F, 0U, 0U);
    if (!saw_start || !online.is_in_game()) {
        return 83;
    }
    for (wope::u32 i = 0U; i < 10U; ++i) {
        (void)online.fixed_step(make_test_tank_input(0U, i), 1.0F / 60.0F);
    }
    if (!online.return_to_lobby()) {
        return 84;
    }
    if (!saw_rematch_lobby || !online.is_in_lobby() || online.stage_id() != 2U ||
        reg.get<battle_city::BattleStateComponent>(state_e).phase !=
            battle_city::GamePhase::MultiplayerLobby) {
        return 85;
    }
    return 0;
}

int test_autopilot_eagle_safety() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<battle_city::BattleStateComponent>(state_e);

    battle_city::BattleCitySimulation sim{reg};
    sim.reset_match(
        battle_city::BattleCitySimConfig{
            .stage_index = 0U,
            .match_seed = battle_city::encode_match_seed(0U, 0xEA61E5AF00ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = battle_city::GamePhase::Playing,
        },
        state_e);

    auto& state = reg.get<battle_city::BattleStateComponent>(state_e);
    state.enemies_remaining_to_spawn = 0U;  // Isolate autopilot firing checks from enemy spawns.
    state.player_autopilot = {true, true, false, false};

    // Remove initial spawn effects so only the explicitly placed flanking test tanks act.
    {
        auto spawn_view = reg.view<battle_city::SpawnEffectComponent>();
        std::vector<entt::entity> to_destroy(spawn_view.begin(), spawn_view.end());
        reg.destroy(to_destroy.begin(), to_destroy.end());
    }

    // Remove the brick walls shielding the Eagle so any unsafe shot immediately destroys it.
    auto& map = reg.get<wope::components::TilemapComponent>(state.tilemap_entity);
    battle_city::set_eagle_fortress_tiles(map, battle_city::TileType::Empty);

    const battle_city::BattleTextures empty_tex{};
    battle_city::TankComponent p0_tank{
        .sim_id = battle_city::alloc_sim_id(state),
        .kind = battle_city::TankKind::Player,
        .player_index = 0U,
        .facing = battle_city::Direction::Right,
        .move_speed = 0.0F,
        .fire_cooldown = 0.1F,
        .hp = 1,
        .max_hp = 1,
        .is_player = true,
        .alive = true,
    };
    battle_city::PlayerTankComponent p0_pt{
        .player_index = 0U,
        .ai_turn_timer = 5.0F,
        .ai_fire_timer = 0.0F,
    };
    (void)battle_city::create_tank_entity(reg, empty_tex, state, p0_tank, {64.0F, 192.0F, 0.0F},
                                          &p0_pt, nullptr);

    battle_city::TankComponent p1_tank{
        .sim_id = battle_city::alloc_sim_id(state),
        .kind = battle_city::TankKind::Player,
        .player_index = 1U,
        .facing = battle_city::Direction::Left,
        .move_speed = 0.0F,
        .fire_cooldown = 0.1F,
        .hp = 1,
        .max_hp = 1,
        .is_player = true,
        .alive = true,
    };
    battle_city::PlayerTankComponent p1_pt{
        .player_index = 1U,
        .ai_turn_timer = 5.0F,
        .ai_fire_timer = 0.0F,
    };
    (void)battle_city::create_tank_entity(reg, empty_tex, state, p1_tank, {112.0F, 192.0F, 0.0F},
                                          &p1_pt, nullptr);

    const std::array<wope::PlayerInputFrame, 2> empty_inputs{};
    for (wope::u32 tick = 0U; tick < 60U; ++tick) {
        sim.advance_tick(tick, empty_inputs);
    }

    const auto& post_state = reg.get<battle_city::BattleStateComponent>(state_e);
    const auto& eagle = reg.get<battle_city::EagleComponent>(post_state.eagle_entity);
    if (eagle.destroyed) {
        std::fprintf(stderr, "Autopilot tank destroyed the Eagle HQ from its flanks\n");
        return 90;
    }
    if (reg.view<battle_city::BulletComponent>().size() != 0U) {
        std::fprintf(stderr, "Autopilot tank fired unsafe bullets toward the Eagle HQ\n");
        return 91;
    }
    return 0;
}

int test_multiplayer_3p_disconnect_zero_desync() {
    constexpr wope::u32 kPeerCount = 3U;
    constexpr wope::u32 kDisconnectTick = 220U;
    constexpr wope::u32 kTargetTicks = 540U;
    const std::array<wope::net::PeerId, kPeerCount> peer_ids = {10U, 20U, 30U};

    wope::net::LoopbackNetwork net{wope::net::SimulatedLinkConfig{
        .base_latency_ms = 60U,
        .jitter_ms = 20U,
        .packet_loss_rate = 0.12F,
        .rng_seed = 0xBC3D15C0ULL,
    }};

    const wope::net::SessionConfig sess_cfg{
        .max_players = battle_city::kMaxPlayers,
        .input_delay = 2U,
        .max_rollback_frames = 12U,
        .checksum_interval = 30U,
        .heartbeat_interval_s = 0.5F,
        .disconnect_timeout_s = 1.5F,
    };

    std::array<std::unique_ptr<wope::net::LoopbackTransport>, kPeerCount> transports{};
    std::array<std::unique_ptr<wope::net::SessionManager>, kPeerCount> sessions{};
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        transports[p] = std::make_unique<wope::net::LoopbackTransport>(net, peer_ids[p]);
        sessions[p] = std::make_unique<wope::net::SessionManager>(*transports[p], sess_cfg);
    }

    if (!sessions[0]->create_room("DC3P")) {
        return 100;
    }
    if (!sessions[1]->join_room(peer_ids[0], "DC3P") ||
        !sessions[2]->join_room(peer_ids[0], "DC3P")) {
        return 101;
    }
    for (wope::u32 step = 0U; step < 300U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->occupied_count() == kPeerCount &&
            sessions[1]->state() == wope::net::SessionState::Lobby &&
            sessions[2]->state() == wope::net::SessionState::Lobby) {
            break;
        }
    }
    sessions[0]->set_lobby_stage(1U);
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        sessions[p]->set_local_ready(true);
    }
    for (wope::u32 step = 0U; step < 300U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->all_ready() && sessions[1]->stage_id() == 1U &&
            sessions[2]->stage_id() == 1U) {
            break;
        }
    }
    if (!sessions[0]->start_match(battle_city::encode_match_seed(1U, 0xDC302026ULL))) {
        return 102;
    }
    for (wope::u32 step = 0U; step < 300U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->state() == wope::net::SessionState::InGame &&
            sessions[1]->state() == wope::net::SessionState::InGame &&
            sessions[2]->state() == wope::net::SessionState::InGame) {
            break;
        }
    }

    struct PeerRig {
        wope::ecs::World world{};
        entt::entity state_e{entt::null};
        std::unique_ptr<battle_city::BattleCitySimulation> sim{};
        std::unique_ptr<wope::net::RollbackSession> rb{};
    };
    std::array<std::unique_ptr<PeerRig>, kPeerCount> rigs{};
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        const wope::net::RollbackConfig rb_cfg = sessions[p]->build_rollback_config();
        auto rig = std::make_unique<PeerRig>();
        rig->state_e = rig->world.create_entity();
        rig->world.registry().emplace<battle_city::BattleStateComponent>(rig->state_e);
        rig->sim = std::make_unique<battle_city::BattleCitySimulation>(rig->world.registry());
        rig->sim->reset_match(
            battle_city::BattleCitySimConfig{
                .stage_index = sessions[p]->stage_id(),
                .match_seed = sessions[p]->match_seed(),
                .is_multiplayer = true,
                .human_count = rb_cfg.player_count,
                .local_player_slot = rb_cfg.local_player_index,
                .start_phase = battle_city::GamePhase::StageIntro,
            },
            rig->state_e);
        rig->rb = std::make_unique<wope::net::RollbackSession>(*rig->sim, *transports[p], rb_cfg);
        rigs[p] = std::move(rig);
    }

    bool peer1_dropped = false;
    for (wope::u32 iter = 0U; iter < 4000U; ++iter) {
        net.advance_time_ms(16U);
        bool survivors_done = true;
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            if (p == 1U) {
                const wope::u32 p1_cur = rigs[p]->rb->stats().current_tick;
                if (p1_cur >= kDisconnectTick) {
                    peer1_dropped = true;
                    continue;  // Abrupt silent disconnect (no LeaveRoomPacket).
                }
                (void)rigs[p]->rb->advance_frame(make_test_tank_input(p, p1_cur), 1.0F / 60.0F);
                continue;
            }
            const wope::u32 cur = rigs[p]->rb->stats().current_tick;
            if (cur < kTargetTicks) {
                survivors_done = false;
                (void)rigs[p]->rb->advance_frame(make_test_tank_input(p, cur), 1.0F / 60.0F);
            } else {
                rigs[p]->rb->poll_network(1.0F / 60.0F);
            }
        }
        if (peer1_dropped && survivors_done) {
            break;
        }
    }

    for (wope::u32 flush = 0U; flush < 60U; ++flush) {
        net.advance_time_ms(16U);
        rigs[0]->rb->poll_network(1.0F / 60.0F);
        rigs[2]->rb->poll_network(1.0F / 60.0F);
    }

    if (!peer1_dropped) {
        return 103;
    }
    for (const wope::u32 p : {0U, 2U}) {
        const auto& st = rigs[p]->rb->stats();
        const auto& bstate =
            rigs[p]->world.registry().get<battle_city::BattleStateComponent>(rigs[p]->state_e);
        if (st.current_tick != kTargetTicks) {
            std::fprintf(stderr, "Survivor peer %u stalled at tick %u\n", p, st.current_tick);
            return 104;
        }
        if (st.desync_count != 0U) {
            std::fprintf(stderr, "Survivor peer %u detected %u desyncs\n", p, st.desync_count);
            return 105;
        }
        if ((st.disconnected_mask & 2U) == 0U || !bstate.player_autopilot[1]) {
            std::fprintf(stderr, "Survivor peer %u missing autopilot takeover for P2\n", p);
            return 106;
        }
    }

    const wope::u64 h0 = wope::net::compute_simulation_hash(*rigs[0]->sim);
    const wope::u64 h2 = wope::net::compute_simulation_hash(*rigs[2]->sim);
    if (h0 != h2) {
        std::fprintf(stderr, "3P disconnect survivor hash mismatch: %llu vs %llu\n",
                     static_cast<unsigned long long>(h0), static_cast<unsigned long long>(h2));
        return 107;
    }
    return 0;
}

}  // namespace

int main() {
    struct Case {
        const char* name;
        int (*fn)();
    };
    const std::array<Case, 9> cases = {{
        {"test_stages_and_art", test_stages_and_art},
        {"test_seed_encoding", test_seed_encoding},
        {"test_simulation_snapshot_determinism", test_simulation_snapshot_determinism},
        {"test_rollback_across_stage_transition", test_rollback_across_stage_transition},
        {"test_multiplayer_rollback_zero_desync", test_multiplayer_rollback_zero_desync},
        {"test_multiplayer_disconnect_ai_takeover", test_multiplayer_disconnect_ai_takeover},
        {"test_online_controller_rematch_flow", test_online_controller_rematch_flow},
        {"test_autopilot_eagle_safety", test_autopilot_eagle_safety},
        {"test_multiplayer_3p_disconnect_zero_desync", test_multiplayer_3p_disconnect_zero_desync},
    }};

    for (const auto& c : cases) {
        const int rc = c.fn();
        if (rc != 0) {
            std::fprintf(stderr, "[FAIL] %s (code %d)\n", c.name, rc);
            return rc;
        }
        std::printf("[PASS] %s\n", c.name);
    }
    return 0;
}
