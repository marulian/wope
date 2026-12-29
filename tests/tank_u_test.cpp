#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "tu_art.hpp"
#include "tu_components.hpp"
#include "tu_simulation.hpp"
#include "tu_stages.hpp"
#include "tu_systems.hpp"
#include "tu_types.hpp"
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
        frame.buttons = tank_u::kInputBtnFire;
    }
    return frame;
}

int test_stages_and_art() {
    const auto solid = tank_u::build_tank_u_solid_flags();
    for (wope::u32 s = 0U; s < tank_u::kStageCount; ++s) {
        const auto stage = tank_u::load_stage(s);
        if (stage.name == nullptr || stage.tiles.size() != tank_u::kGridSize * tank_u::kGridSize ||
            stage.enemy_wave.empty()) {
            std::fprintf(stderr, "Stage %u invalid dimensions/wave\n", s);
            return 10;
        }
        // All 4 player spawn pads must be clear of solid tiles.
        for (wope::u32 p = 0U; p < tank_u::kMaxPlayers; ++p) {
            const wope::Vec2 pad = tank_u::player_spawn_pos(p);
            const wope::u32 tx = static_cast<wope::u32>(pad.x / 8.0F);
            const wope::u32 ty = static_cast<wope::u32>(pad.y / 8.0F);
            for (wope::u32 dy = 0U; dy < 2U; ++dy) {
                for (wope::u32 dx = 0U; dx < 2U; ++dx) {
                    const wope::usize idx = static_cast<wope::usize>(ty + dy) * tank_u::kGridSize +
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

    const auto tileset = tank_u::build_tileset_rgba();
    const wope::usize tileset_bytes = static_cast<wope::usize>(tank_u::kTilesetWidth) *
                                      static_cast<wope::usize>(tank_u::kTilesetHeight) * 4U;
    if (tileset.size() != tileset_bytes) {
        return 12;
    }

    if (!is_cutout_rgba(tank_u::build_tank_sheet_rgba(),
                        static_cast<wope::usize>(tank_u::kTankSheetWidth) *
                            static_cast<wope::usize>(tank_u::kTankSheetHeight) * 4U)) {
        return 13;
    }
    if (!is_cutout_rgba(tank_u::build_forest_tile_rgba(),
                        static_cast<wope::usize>(tank_u::kSubTileSize) *
                            static_cast<wope::usize>(tank_u::kSubTileSize) * 4U)) {
        return 14;
    }
    if (!is_cutout_rgba(tank_u::build_eagle_sheet_rgba(),
                        static_cast<wope::usize>(tank_u::kEagleSheetWidth) *
                            static_cast<wope::usize>(tank_u::kEagleSheetHeight) * 4U)) {
        return 15;
    }
    if (!is_cutout_rgba(tank_u::build_bullet_sheet_rgba(),
                        static_cast<wope::usize>(tank_u::kBulletSheetWidth) *
                            static_cast<wope::usize>(tank_u::kBulletSheetHeight) * 4U)) {
        return 16;
    }
    if (!is_cutout_rgba(tank_u::build_explosion_sheet_rgba(),
                        static_cast<wope::usize>(tank_u::kExplosionSheetWidth) *
                            static_cast<wope::usize>(tank_u::kExplosionSheetHeight) * 4U)) {
        return 17;
    }
    if (!is_cutout_rgba(tank_u::build_spawn_star_sheet_rgba(),
                        static_cast<wope::usize>(tank_u::kSpawnStarSheetWidth) *
                            static_cast<wope::usize>(tank_u::kSpawnStarSheetHeight) * 4U)) {
        return 18;
    }
    if (!is_cutout_rgba(tank_u::build_shield_sheet_rgba(),
                        static_cast<wope::usize>(tank_u::kShieldSheetWidth) *
                            static_cast<wope::usize>(tank_u::kShieldSheetHeight) * 4U)) {
        return 19;
    }
    const auto powerups = tank_u::build_powerup_sheet_rgba();
    const wope::usize powerup_bytes = static_cast<wope::usize>(tank_u::kPowerUpSheetWidth) *
                                      static_cast<wope::usize>(tank_u::kPowerUpSheetHeight) *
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
    if (!is_cutout_rgba(tank_u::build_hud_icons_rgba(),
                        static_cast<wope::usize>(tank_u::kHudIconWidth) *
                            static_cast<wope::usize>(tank_u::kHudIconHeight) * 4U)) {
        return 21;
    }
    return 0;
}

int test_seed_encoding() {
    const wope::u64 upper = 0xCAFEBABE12345600ULL;
    for (wope::u32 s = 0U; s < tank_u::kStageCount; ++s) {
        const wope::u64 seed = tank_u::encode_match_seed(s, upper);
        if (tank_u::decode_match_stage(seed) != s) {
            return 30;
        }
        if ((seed & ~0xFFULL) != (upper & ~0xFFULL)) {
            return 31;
        }
    }
    if (tank_u::decode_match_stage(0x00FFULL) != 0U) {
        return 32;
    }
    return 0;
}

int test_simulation_snapshot_determinism() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u::TankUStateComponent>(state_e);

    tank_u::TankUSimulation sim{reg};
    sim.reset_match(
        tank_u::TankUSimConfig{
            .stage_index = 0U,
            .match_seed = tank_u::encode_match_seed(0U, 0x1122334455667700ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = tank_u::GamePhase::StageIntro,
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

    const auto& st = reg.get<tank_u::TankUStateComponent>(state_e);
    if (st.phase != tank_u::GamePhase::Playing || st.enemies_spawned_count == 0U) {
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
    reg.emplace<tank_u::TankUStateComponent>(state_e);

    tank_u::TankUSimulation sim{reg};
    sim.reset_match(
        tank_u::TankUSimConfig{
            .stage_index = 0U,
            .match_seed = tank_u::encode_match_seed(0U, 0xABCDEF1234567800ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = tank_u::GamePhase::Playing,
        },
        state_e);

    auto& st = reg.get<tank_u::TankUStateComponent>(state_e);
    // Modify a brick tile in Stage 1 and arm StageClear about to transition to Stage 2.
    auto& map_before = reg.get<wope::components::TilemapComponent>(st.tilemap_entity);
    map_before.tiles[2U] = static_cast<wope::u16>(tank_u::TileType::Empty);
    const wope::usize stage1_forest_count = reg.view<tank_u::ForestTileComponent>().size();
    st.phase = tank_u::GamePhase::StageClear;
    st.phase_timer = 0.05F;

    std::vector<wope::u8> snap_stage1{};
    wope::net::ByteWriter writer{snap_stage1};
    sim.save_state(writer);
    const wope::u64 h_stage1 = wope::net::compute_simulation_hash(sim);

    const std::array<wope::PlayerInputFrame, 2> empty_inputs{};
    for (wope::u32 tick = 0U; tick < 15U; ++tick) {
        sim.advance_tick(tick, empty_inputs);
    }

    const auto& st_after = reg.get<tank_u::TankUStateComponent>(state_e);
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
    const auto& st_restored = reg.get<tank_u::TankUStateComponent>(state_e);
    const auto& map_restored =
        reg.get<wope::components::TilemapComponent>(st_restored.tilemap_entity);
    const wope::usize restored_forest_count = reg.view<tank_u::ForestTileComponent>().size();
    if (st_restored.stage_index != 0U ||
        map_restored.tiles[2U] != static_cast<wope::u16>(tank_u::TileType::Empty) ||
        restored_forest_count != stage1_forest_count ||
        wope::net::compute_simulation_hash(sim) != h_stage1) {
        std::fprintf(stderr, "Stage rollback did not cleanly restore Stage 1 state\n");
        return 52;
    }

    // Re-advance across the stage transition and confirm identical Stage 2 hash.
    for (wope::u32 tick = 0U; tick < 15U; ++tick) {
        sim.advance_tick(tick, empty_inputs);
    }
    if (reg.get<tank_u::TankUStateComponent>(state_e).stage_index != 1U ||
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
        .rng_seed = 0x7A51A1DEULL,
    }};

    const wope::net::SessionConfig sess_cfg{
        .max_players = tank_u::kMaxPlayers,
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

    if (!sessions[0]->create_room("TUMP")) {
        return 60;
    }
    if (!sessions[1]->join_room(peer_ids[0], "TUMP") ||
        !sessions[2]->join_room(peer_ids[0], "TUMP")) {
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

    const wope::u64 match_seed = tank_u::encode_match_seed(1U, 0x7A20260000ULL);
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
        std::unique_ptr<tank_u::TankUSimulation> sim{};
        std::unique_ptr<wope::net::RollbackSession> rb{};
    };

    std::array<std::unique_ptr<PeerRig>, kPeerCount> rigs{};
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        const wope::net::RollbackConfig rb_cfg = sessions[p]->build_rollback_config();
        const wope::u64 peer_seed = sessions[p]->match_seed();
        const wope::u32 sid = sessions[p]->stage_id();

        auto rig = std::make_unique<PeerRig>();
        rig->state_e = rig->world.create_entity();
        rig->world.registry().emplace<tank_u::TankUStateComponent>(rig->state_e);
        rig->sim = std::make_unique<tank_u::TankUSimulation>(rig->world.registry());
        rig->sim->reset_match(
            tank_u::TankUSimConfig{
                .stage_index = sid,
                .match_seed = peer_seed,
                .is_multiplayer = true,
                .human_count = rb_cfg.player_count,
                .local_player_slot = rb_cfg.local_player_index,
                .start_phase = tank_u::GamePhase::StageIntro,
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
    reg.emplace<tank_u::TankUStateComponent>(state_e);

    tank_u::TankUSimulation sim{reg};
    sim.reset_match(
        tank_u::TankUSimConfig{
            .stage_index = 0U,
            .match_seed = tank_u::encode_match_seed(0U, 0x2233445500ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = tank_u::GamePhase::Playing,
        },
        state_e);

    // Advance directly until initial player spawn stars materialize before creating RollbackSession
    // (otherwise a silent remote peer stalls RollbackSession at max_rollback_frames=12).
    const std::array<wope::PlayerInputFrame, 2> idle_inputs{};
    for (wope::u32 i = 0U; i < 45U; ++i) {
        sim.advance_tick(i, idle_inputs);
    }
    const auto& st_before = reg.get<tank_u::TankUStateComponent>(state_e);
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
    const auto& st_after = reg.get<tank_u::TankUStateComponent>(state_e);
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
    reg.emplace<tank_u::TankUStateComponent>(state_e);

    tank_u::TankUSimulation sim{reg};
    wope::net::WebTransport tp{100U};

    bool saw_start = false;
    bool saw_rematch_lobby = false;
    wope::net::OnlineController online{
        tp,
        sim,
        wope::net::SessionConfig{
            .max_players = tank_u::kMaxPlayers,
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
                    tank_u::TankUSimConfig{
                        .stage_index = stage_id,
                        .is_multiplayer = true,
                        .human_count = 1U,
                        .local_player_slot = 0U,
                        .start_phase = tank_u::GamePhase::MultiplayerLobby,
                    },
                    state_e);
            },
            .on_stage_changed = [&](wope::u32 stage_id, wope::u32) {
                reg.get<tank_u::TankUStateComponent>(state_e).stage_index = stage_id;
            },
            .on_start_match = [&](const wope::net::OnlineMatchInfo& match) {
                saw_start = true;
                sim.reset_match(
                    tank_u::TankUSimConfig{
                        .stage_index = match.stage_id,
                        .match_seed = match.match_seed,
                        .is_multiplayer = true,
                        .human_count = match.rollback_config.player_count,
                        .local_player_slot = match.rollback_config.local_player_index,
                        .start_phase = tank_u::GamePhase::StageIntro,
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
    if (!online.start_match(tank_u::encode_match_seed(2U, 0x99887700ULL))) {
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
        reg.get<tank_u::TankUStateComponent>(state_e).phase !=
            tank_u::GamePhase::MultiplayerLobby) {
        return 85;
    }
    return 0;
}

int test_autopilot_eagle_safety() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u::TankUStateComponent>(state_e);

    tank_u::TankUSimulation sim{reg};
    sim.reset_match(
        tank_u::TankUSimConfig{
            .stage_index = 0U,
            .match_seed = tank_u::encode_match_seed(0U, 0xEA61E5AF00ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = tank_u::GamePhase::Playing,
        },
        state_e);

    auto& state = reg.get<tank_u::TankUStateComponent>(state_e);
    state.enemies_remaining_to_spawn = 0U;  // Isolate autopilot firing checks from enemy spawns.
    state.player_autopilot = {true, true, false, false};

    // Remove initial spawn effects so only the explicitly placed flanking test tanks act.
    {
        auto spawn_view = reg.view<tank_u::SpawnEffectComponent>();
        std::vector<entt::entity> to_destroy(spawn_view.begin(), spawn_view.end());
        reg.destroy(to_destroy.begin(), to_destroy.end());
    }

    // Remove the brick walls shielding the Eagle so any unsafe shot immediately destroys it.
    auto& map = reg.get<wope::components::TilemapComponent>(state.tilemap_entity);
    tank_u::set_eagle_fortress_tiles(map, tank_u::TileType::Empty);

    const tank_u::TankUTextures empty_tex{};
    tank_u::TankComponent p0_tank{
        .sim_id = tank_u::alloc_sim_id(state),
        .kind = tank_u::TankKind::Player,
        .player_index = 0U,
        .facing = tank_u::Direction::Right,
        .move_speed = 0.0F,
        .fire_cooldown = 0.1F,
        .hp = 1,
        .max_hp = 1,
        .is_player = true,
        .alive = true,
    };
    tank_u::PlayerTankComponent p0_pt{
        .player_index = 0U,
        .ai_turn_timer = 5.0F,
        .ai_fire_timer = 0.0F,
    };
    (void)tank_u::create_tank_entity(reg, empty_tex, state, p0_tank, {64.0F, 192.0F, 0.0F},
                                          &p0_pt, nullptr);

    tank_u::TankComponent p1_tank{
        .sim_id = tank_u::alloc_sim_id(state),
        .kind = tank_u::TankKind::Player,
        .player_index = 1U,
        .facing = tank_u::Direction::Left,
        .move_speed = 0.0F,
        .fire_cooldown = 0.1F,
        .hp = 1,
        .max_hp = 1,
        .is_player = true,
        .alive = true,
    };
    tank_u::PlayerTankComponent p1_pt{
        .player_index = 1U,
        .ai_turn_timer = 5.0F,
        .ai_fire_timer = 0.0F,
    };
    (void)tank_u::create_tank_entity(reg, empty_tex, state, p1_tank, {112.0F, 192.0F, 0.0F},
                                          &p1_pt, nullptr);

    const std::array<wope::PlayerInputFrame, 2> empty_inputs{};
    for (wope::u32 tick = 0U; tick < 60U; ++tick) {
        sim.advance_tick(tick, empty_inputs);
    }

    const auto& post_state = reg.get<tank_u::TankUStateComponent>(state_e);
    const auto& eagle = reg.get<tank_u::EagleComponent>(post_state.eagle_entity);
    if (eagle.destroyed) {
        std::fprintf(stderr, "Autopilot tank destroyed the Eagle HQ from its flanks\n");
        return 90;
    }
    if (reg.view<tank_u::BulletComponent>().size() != 0U) {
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
        .rng_seed = 0x7A3D15C0ULL,
    }};

    const wope::net::SessionConfig sess_cfg{
        .max_players = tank_u::kMaxPlayers,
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
    if (!sessions[0]->start_match(tank_u::encode_match_seed(1U, 0xDC302026ULL))) {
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
        std::unique_ptr<tank_u::TankUSimulation> sim{};
        std::unique_ptr<wope::net::RollbackSession> rb{};
    };
    std::array<std::unique_ptr<PeerRig>, kPeerCount> rigs{};
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        const wope::net::RollbackConfig rb_cfg = sessions[p]->build_rollback_config();
        auto rig = std::make_unique<PeerRig>();
        rig->state_e = rig->world.create_entity();
        rig->world.registry().emplace<tank_u::TankUStateComponent>(rig->state_e);
        rig->sim = std::make_unique<tank_u::TankUSimulation>(rig->world.registry());
        rig->sim->reset_match(
            tank_u::TankUSimConfig{
                .stage_index = sessions[p]->stage_id(),
                .match_seed = sessions[p]->match_seed(),
                .is_multiplayer = true,
                .human_count = rb_cfg.player_count,
                .local_player_slot = rb_cfg.local_player_index,
                .start_phase = tank_u::GamePhase::StageIntro,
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
            rigs[p]->world.registry().get<tank_u::TankUStateComponent>(rigs[p]->state_e);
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

int test_spawn_overlap_wait_and_escape() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u::TankUStateComponent>(state_e);

    tank_u::TankUSimulation sim{reg};
    sim.reset_match(
        tank_u::TankUSimConfig{
            .stage_index = 0U,
            .match_seed = tank_u::encode_match_seed(0U, 0x5A0A0E1200ULL),
            .is_multiplayer = false,
            .human_count = 1U,
            .local_player_slot = 0U,
            .start_phase = tank_u::GamePhase::Playing,
        },
        state_e);

    auto& state = reg.get<tank_u::TankUStateComponent>(state_e);
    state.enemies_remaining_to_spawn = 0U;
    state.enemies_alive = 1U;

    // Clear initial spawn effects and clear walls in an open arena band for deterministic movement.
    {
        auto spawn_view = reg.view<tank_u::SpawnEffectComponent>();
        std::vector<entt::entity> to_destroy(spawn_view.begin(), spawn_view.end());
        reg.destroy(to_destroy.begin(), to_destroy.end());
    }
    auto& map = reg.get<wope::components::TilemapComponent>(state.tilemap_entity);
    std::fill(map.tiles.begin(), map.tiles.end(), static_cast<wope::u16>(tank_u::TileType::Empty));

    const tank_u::TankUTextures empty_tex{};

    // --- Part 1: Spawn waits while another tank occupies the pad, then spawns once cleared ---
    const wope::Vec3 pad_pos{96.0F, 0.0F, 0.0F};
    tank_u::TankComponent blocker_p0{
        .sim_id = tank_u::alloc_sim_id(state),
        .kind = tank_u::TankKind::Player,
        .player_index = 0U,
        .facing = tank_u::Direction::Down,
        .move_speed = 58.0F,
        .fire_cooldown = 0.22F,
        .hp = 1,
        .max_hp = 1,
        .shield_timer = 3.0F,
        .is_player = true,
        .alive = true,
    };
    const entt::entity p0_e =
        tank_u::create_tank_entity(reg, empty_tex, state, blocker_p0, pad_pos, nullptr, nullptr);

    const tank_u::SpawnEffectComponent enemy_sp{
        .sim_id = tank_u::alloc_sim_id(state),
        .kind = tank_u::TankKind::Basic,
        .player_index = 0U,
        .is_player = false,
        .is_bonus = false,
        .timer = 0.0F,
        .duration = 0.70F,
        .frame = 0U,
    };
    (void)tank_u::create_spawn_effect_entity(reg, empty_tex, enemy_sp, pad_pos);

    const std::array<wope::PlayerInputFrame, 1> idle_input{};
    // Advance past 0.70s (55 ticks ~ 0.92s) with player parked on the pad: enemy must wait.
    for (wope::u32 tick = 0U; tick < 55U; ++tick) {
        sim.advance_tick(tick, idle_input);
    }
    if (reg.view<tank_u::EnemyTankComponent>().size() != 0U ||
        reg.view<tank_u::SpawnEffectComponent>().size() != 1U) {
        std::fprintf(stderr, "Enemy spawned prematurely onto an occupied pad\n");
        return 110;
    }

    // Snapshot while the spawn star is actively deferred mid-wait to verify rollback determinism.
    std::vector<wope::u8> mid_wait_snap{};
    {
        wope::net::ByteWriter w{mid_wait_snap};
        sim.save_state(w);
    }
    const wope::u64 mid_wait_hash = wope::net::compute_simulation_hash(sim);

    // Drive player Down to clear the pad: enemy must materialize promptly once space is free.
    wope::PlayerInputFrame move_down{};
    move_down.move_y = 127;
    const std::array<wope::PlayerInputFrame, 1> down_input{move_down};
    for (wope::u32 tick = 55U; tick < 95U; ++tick) {
        sim.advance_tick(tick, down_input);
    }
    if (reg.view<tank_u::EnemyTankComponent>().size() != 1U ||
        reg.view<tank_u::SpawnEffectComponent>().size() != 0U) {
        std::fprintf(stderr, "Enemy did not materialize after spawn pad cleared\n");
        return 111;
    }
    if (reg.get<wope::components::TransformComponent>(p0_e).position.y < 20.0F) {
        std::fprintf(stderr, "Player tank failed to move clear of spawn pad\n");
        return 112;
    }
    const wope::u64 post_clear_hash = wope::net::compute_simulation_hash(sim);

    // Restore the mid-wait snapshot and replay identical inputs: must match byte-for-byte.
    {
        wope::net::ByteReader r{mid_wait_snap};
        if (!sim.load_state(r) || wope::net::compute_simulation_hash(sim) != mid_wait_hash) {
            std::fprintf(stderr, "Mid-wait spawn snapshot restore mismatch\n");
            return 117;
        }
    }
    for (wope::u32 tick = 55U; tick < 95U; ++tick) {
        sim.advance_tick(tick, down_input);
    }
    if (wope::net::compute_simulation_hash(sim) != post_clear_hash) {
        std::fprintf(stderr, "Mid-wait spawn rollback replay diverged\n");
        return 118;
    }

    // --- Part 2: Parked/frozen occupant past wait cap -> tank still spawns and neither locks ---
    {
        auto tview = reg.view<tank_u::TankComponent>();
        std::vector<entt::entity> to_destroy(tview.begin(), tview.end());
        reg.destroy(to_destroy.begin(), to_destroy.end());
    }
    state.player_entity = entt::null;
    state.player_entities.fill(entt::null);
    state.freeze_timer = 10.0F;  // Freeze enemy so it remains parked on player's spawn pad.

    const wope::Vec2 p0_pad = tank_u::player_spawn_pos(0U);
    tank_u::TankComponent parked_enemy{
        .sim_id = tank_u::alloc_sim_id(state),
        .kind = tank_u::TankKind::Basic,
        .facing = tank_u::Direction::Down,
        .move_speed = 38.0F,
        .hp = 1,
        .max_hp = 1,
        .is_player = false,
        .alive = true,
    };
    const entt::entity parked_enemy_e = tank_u::create_tank_entity(
        reg, empty_tex, state, parked_enemy, {p0_pad.x, p0_pad.y, 0.0F}, nullptr, nullptr);

    const tank_u::SpawnEffectComponent player_sp{
        .sim_id = tank_u::alloc_sim_id(state),
        .kind = tank_u::TankKind::Player,
        .player_index = 0U,
        .is_player = true,
        .is_bonus = false,
        .timer = 0.0F,
        .duration = 0.70F,
        .frame = 0U,
    };
    (void)tank_u::create_spawn_effect_entity(reg, empty_tex, player_sp, {p0_pad.x, p0_pad.y, 0.0F});

    // Advance past duration + kMaxSpawnWaitExtra (0.70 + 1.50 = 2.20s -> 140 ticks ~ 2.33s).
    for (wope::u32 tick = 100U; tick < 240U; ++tick) {
        sim.advance_tick(tick, idle_input);
    }
    const entt::entity respawned_p0 = state.player_entities[0];
    if (respawned_p0 == entt::null || !reg.valid(respawned_p0)) {
        std::fprintf(stderr, "Player tank failed to spawn after max wait cap on occupied pad\n");
        return 113;
    }

    // Drive respawned player Up out of the overlapping enemy: must not be hard-locked!
    wope::PlayerInputFrame move_up{};
    move_up.move_y = -127;
    const std::array<wope::PlayerInputFrame, 1> up_input{move_up};
    for (wope::u32 tick = 240U; tick < 275U; ++tick) {
        sim.advance_tick(tick, up_input);
    }
    const wope::Vec3 p0_escaped = reg.get<wope::components::TransformComponent>(respawned_p0).position;
    if (p0_escaped.y > p0_pad.y - 16.0F) {
        std::fprintf(stderr, "Respawned player stayed stuck on overlapping enemy (y=%.2f vs pad=%.2f)\n",
                     p0_escaped.y, p0_pad.y);
        return 114;
    }

    // Once separated, driving back Down into the enemy must be blocked cleanly (solid collision restored).
    for (wope::u32 tick = 275U; tick < 330U; ++tick) {
        sim.advance_tick(tick, down_input);
    }
    const wope::Vec3 p0_blocked = reg.get<wope::components::TransformComponent>(respawned_p0).position;
    const wope::Vec3 enemy_pos = reg.get<wope::components::TransformComponent>(parked_enemy_e).position;
    const wope::RectF p0_box{p0_blocked.x + 1.0F, p0_blocked.y + 1.0F, 14.0F, 14.0F};
    const wope::RectF enemy_box{enemy_pos.x + 1.0F, enemy_pos.y + 1.0F, 14.0F, 14.0F};
    if (wope::components::rects_overlap(p0_box, enemy_box) ||
        p0_blocked.y > enemy_pos.y - 14.0F) {
        std::fprintf(stderr, "Separated tanks overlapped when driving back together\n");
        return 115;
    }

    // Verify an unfrozen occupant tank can also move freely out while the other tank stays idle.
    state.freeze_timer = 0.0F;
    reg.get<wope::components::TransformComponent>(respawned_p0).position = {96.0F, 96.0F, 0.0F};
    reg.get<wope::components::TransformComponent>(parked_enemy_e).position = {96.0F, 96.0F, 0.0F};
    reg.get<tank_u::TankComponent>(parked_enemy_e).facing = tank_u::Direction::Up;
    reg.get<tank_u::TankComponent>(parked_enemy_e).move_speed = 48.0F;
    reg.get<tank_u::EnemyTankComponent>(parked_enemy_e).ai_turn_timer = 5.0F;
    reg.get<tank_u::EnemyTankComponent>(parked_enemy_e).ai_fire_timer = 5.0F;
    for (wope::u32 tick = 330U; tick < 365U; ++tick) {
        sim.advance_tick(tick, idle_input);
    }
    const wope::Vec3 enemy_escaped =
        reg.get<wope::components::TransformComponent>(parked_enemy_e).position;
    if (enemy_escaped.y > 96.0F - 16.0F) {
        std::fprintf(stderr, "Unfrozen occupant enemy stayed stuck on overlapping player (y=%.2f)\n",
                     enemy_escaped.y);
        return 119;
    }

    // --- Part 3: Head-on fast approach must never step into overlap or lock ---
    reg.get<wope::components::TransformComponent>(respawned_p0).position = {64.0F, 96.0F, 0.0F};
    reg.get<tank_u::TankComponent>(respawned_p0).facing = tank_u::Direction::Right;
    reg.get<wope::components::TransformComponent>(parked_enemy_e).position = {79.2F, 96.0F, 0.0F};
    reg.get<tank_u::TankComponent>(parked_enemy_e).facing = tank_u::Direction::Left;
    reg.get<tank_u::TankComponent>(parked_enemy_e).move_speed = 62.0F;
    reg.get<tank_u::EnemyTankComponent>(parked_enemy_e).ai_turn_timer = 5.0F;
    reg.get<tank_u::EnemyTankComponent>(parked_enemy_e).ai_fire_timer = 5.0F;

    wope::PlayerInputFrame move_right{};
    move_right.move_x = 127;
    const std::array<wope::PlayerInputFrame, 1> right_input{move_right};
    for (wope::u32 tick = 365U; tick < 385U; ++tick) {
        sim.advance_tick(tick, right_input);
        const auto& ptf = reg.get<wope::components::TransformComponent>(respawned_p0);
        const auto& etf = reg.get<wope::components::TransformComponent>(parked_enemy_e);
        const wope::RectF pb{ptf.position.x + 1.0F, ptf.position.y + 1.0F, 14.0F, 14.0F};
        const wope::RectF eb{etf.position.x + 1.0F, etf.position.y + 1.0F, 14.0F, 14.0F};
        if (wope::components::rects_overlap(pb, eb)) {
            std::fprintf(stderr, "Head-on moving tanks stepped into overlap on tick %u\n", tick);
            return 116;
        }
    }

    // Reversing after head-on contact must move freely without sticking.
    const wope::f32 pre_reverse_x =
        reg.get<wope::components::TransformComponent>(respawned_p0).position.x;
    wope::PlayerInputFrame move_left{};
    move_left.move_x = -127;
    const std::array<wope::PlayerInputFrame, 1> left_input{move_left};
    for (wope::u32 tick = 385U; tick < 400U; ++tick) {
        sim.advance_tick(tick, left_input);
    }
    if (reg.get<wope::components::TransformComponent>(respawned_p0).position.x >
        pre_reverse_x - 8.0F) {
        std::fprintf(stderr, "Player tank stuck after head-on collision stop\n");
        return 120;
    }

    // --- Part 4: Grid-rail turn snap must not snap player into an adjacent tank ---
    state.freeze_timer = 10.0F;
    reg.get<wope::components::TransformComponent>(parked_enemy_e).position = {19.5F, 96.0F, 0.0F};
    reg.get<wope::components::TransformComponent>(respawned_p0).position = {35.0F, 96.0F, 0.0F};
    reg.get<tank_u::TankComponent>(respawned_p0).facing = tank_u::Direction::Right;
    sim.advance_tick(400U, up_input);
    {
        const auto& ptf = reg.get<wope::components::TransformComponent>(respawned_p0);
        const auto& etf = reg.get<wope::components::TransformComponent>(parked_enemy_e);
        const wope::RectF pb{ptf.position.x + 1.0F, ptf.position.y + 1.0F, 14.0F, 14.0F};
        const wope::RectF eb{etf.position.x + 1.0F, etf.position.y + 1.0F, 14.0F, 14.0F};
        if (std::abs(ptf.position.x - 35.0F) > 0.01F || wope::components::rects_overlap(pb, eb)) {
            std::fprintf(stderr, "Grid-rail turn snap pushed player into adjacent tank (x=%.2f)\n",
                         ptf.position.x);
            return 121;
        }
    }
    return 0;
}

}  // namespace

int main() {
    struct Case {
        const char* name;
        int (*fn)();
    };
    const std::array<Case, 10> cases = {{
        {"test_stages_and_art", test_stages_and_art},
        {"test_seed_encoding", test_seed_encoding},
        {"test_simulation_snapshot_determinism", test_simulation_snapshot_determinism},
        {"test_rollback_across_stage_transition", test_rollback_across_stage_transition},
        {"test_multiplayer_rollback_zero_desync", test_multiplayer_rollback_zero_desync},
        {"test_multiplayer_disconnect_ai_takeover", test_multiplayer_disconnect_ai_takeover},
        {"test_online_controller_rematch_flow", test_online_controller_rematch_flow},
        {"test_autopilot_eagle_safety", test_autopilot_eagle_safety},
        {"test_multiplayer_3p_disconnect_zero_desync", test_multiplayer_3p_disconnect_zero_desync},
        {"test_spawn_overlap_wait_and_escape", test_spawn_overlap_wait_and_escape},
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
