#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "tu3d_assets.hpp"
#include "tu3d_components.hpp"
#include "tu3d_renderer.hpp"
#include "tu3d_simulation.hpp"
#include "tu3d_stages.hpp"
#include "tu3d_systems.hpp"
#include "tu3d_types.hpp"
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
        frame.move_x = (slot % 2U == 0U) ? -127 : 127;
    } else if (phase < 140U) {
        frame.move_y = -127;
    } else {
        frame.move_x = (slot % 2U == 0U) ? 127 : -127;
    }
    if (phase < 140U && ((tick + slot * 13U) % 18U) < 4U) {
        frame.buttons = tank_u_3d::kInputBtnFire;
    }
    return frame;
}

int test_stages_and_3d_assets() {
    if (tank_u_3d::kStageCount != 4U) {
        std::fprintf(stderr, "Expected 4 stages, got %u\n", tank_u_3d::kStageCount);
        return 9;
    }

    const auto solid = tank_u_3d::build_tank_u_solid_flags();
    static constexpr std::array<wope::Vec2, 3> kEnemyPads = {{
        {0.0F, 0.0F},
        {96.0F, 0.0F},
        {192.0F, 0.0F},
    }};

    for (wope::u32 s = 0U; s < tank_u_3d::kStageCount; ++s) {
        const auto stage = tank_u_3d::load_stage(s);
        if (stage.name == nullptr ||
            stage.tiles.size() != tank_u_3d::kGridSize * tank_u_3d::kGridSize ||
            stage.enemy_wave.empty()) {
            std::fprintf(stderr, "3D Stage %u invalid dimensions/wave\n", s);
            return 10;
        }
        if ((s == 3U) != stage.has_giant_enemy) {
            std::fprintf(stderr, "Stage %u has_giant_enemy mismatch\n", s);
            return 10;
        }
        // All 4 player spawn pads must be clear of solid tiles.
        for (wope::u32 p = 0U; p < tank_u_3d::kMaxPlayers; ++p) {
            const wope::Vec2 pad = tank_u_3d::player_spawn_pos(p);
            const wope::u32 tx = static_cast<wope::u32>(pad.x / 8.0F);
            const wope::u32 ty = static_cast<wope::u32>(pad.y / 8.0F);
            for (wope::u32 dy = 0U; dy < 2U; ++dy) {
                for (wope::u32 dx = 0U; dx < 2U; ++dx) {
                    const wope::usize idx =
                        static_cast<wope::usize>(ty + dy) * tank_u_3d::kGridSize +
                        static_cast<wope::usize>(tx + dx);
                    const wope::u16 tile = stage.tiles[idx];
                    if (tile < solid.size() && solid[tile] != 0U) {
                        std::fprintf(stderr, "3D Stage %u P%u spawn pad blocked\n", s, p + 1U);
                        return 11;
                    }
                }
            }
        }

        // Verify all 4 prop kinds exist in every stage and none block spawn pads or Eagle entrance.
        std::array<wope::u32, static_cast<wope::usize>(tank_u_3d::PropKind::Count)> kind_counts{};
        for (const auto& prop : stage.props) {
            const wope::usize ki = static_cast<wope::usize>(prop.kind);
            if (ki >= kind_counts.size()) {
                return 11;
            }
            ++kind_counts[ki];
            const wope::RectF prect{prop.sim_pos.x - 6.0F, prop.sim_pos.y - 6.0F, 12.0F, 12.0F};
            for (wope::u32 p = 0U; p < tank_u_3d::kMaxPlayers; ++p) {
                const wope::Vec2 pad = tank_u_3d::player_spawn_pos(p);
                const wope::RectF pad_rect{pad.x, pad.y, 16.0F, 16.0F};
                if (wope::components::rects_overlap(prect, pad_rect)) {
                    std::fprintf(stderr, "Stage %u prop overlaps P%u spawn pad\n", s, p + 1U);
                    return 11;
                }
            }
            for (const auto& epad : kEnemyPads) {
                const wope::RectF er{epad.x, epad.y, 16.0F, 16.0F};
                if (wope::components::rects_overlap(prect, er)) {
                    std::fprintf(stderr, "Stage %u prop overlaps enemy spawn pad\n", s);
                    return 11;
                }
            }
            const wope::RectF eagle_zone{80.0F, 176.0F, 48.0F, 32.0F};
            if (wope::components::rects_overlap(prect, eagle_zone)) {
                std::fprintf(stderr, "Stage %u prop overlaps Eagle fortress zone\n", s);
                return 11;
            }
        }
        for (wope::usize ki = 0U; ki < kind_counts.size(); ++ki) {
            if (kind_counts[ki] == 0U) {
                std::fprintf(stderr, "Stage %u missing PropKind %zu\n", s, ki);
                return 11;
            }
        }
    }

    tank_u_3d::Assets3D assets{};
    assets.build();
    if (!assets.brick_tex.valid() || !assets.steel_tex.valid() || !assets.water_tex[0].valid() ||
        !assets.ice_tex.valid() || !assets.ground_tex.valid() || !assets.forest_tex.valid() ||
        !assets.tread_tex[0].valid() || !assets.tread_tex[1].valid()) {
        return 12;
    }
    if (!is_cutout_rgba(assets.forest_tex.pixels.bytes(), 16U * 16U * 4U)) {
        return 13;
    }
    if (!is_cutout_rgba(tank_u_3d::build_hud_icons_rgba(),
                        static_cast<wope::usize>(tank_u_3d::kHudIconWidth) *
                            static_cast<wope::usize>(tank_u_3d::kHudIconHeight) * 4U)) {
        return 14;
    }
    for (const auto& pt : assets.player_tanks) {
        if (pt.treads.empty() || pt.hull.empty() || pt.turret.empty() || pt.barrel.empty()) {
            return 15;
        }
    }
    if (assets.basic_enemy.hull.empty() || assets.fast_enemy.hull.empty() ||
        assets.power_enemy.hull.empty() || assets.armor_enemy.hull.empty() ||
        assets.eagle_alive.empty() || assets.eagle_dead.empty() ||
        assets.tree_canopy.empty() || assets.shield_dome.empty() ||
        assets.player_gem.empty() || assets.brick_collapse_mesh.empty() ||
        assets.muzzle_flash_mesh.empty()) {
        return 16;
    }
    for (const auto& pu_mesh : assets.powerup_icons) {
        if (pu_mesh.empty()) {
            return 17;
        }
    }
    for (const auto& prop_mesh : assets.prop_meshes) {
        if (prop_mesh.empty()) {
            return 18;
        }
    }
    const auto& gm = assets.giant_enemy;
    if (gm.pelvis.empty() || gm.torso.empty() || gm.head.empty() || gm.visor.empty() ||
        gm.shoulder_l.empty() || gm.shoulder_r.empty() || gm.upper_arm.empty() ||
        gm.forearm.empty() || gm.thigh.empty() || gm.shin_foot.empty()) {
        return 19;
    }
    return 0;
}

int test_3d_perspective_rendering_all_stages() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u_3d::TankU3DStateComponent>(state_e);

    tank_u_3d::TankU3DSimulation sim{reg};
    tank_u_3d::TankU3DRenderer ren{};
    ren.initialize(tank_u_3d::kViewportWidth, tank_u_3d::kViewportHeight);

    for (wope::u32 s = 0U; s < tank_u_3d::kStageCount; ++s) {
        sim.reset_match(
            tank_u_3d::TankU3DSimConfig{
                .stage_index = s,
                .match_seed = 0ULL,
                .is_multiplayer = false,
                .human_count = 1U,
                .local_player_slot = 0U,
                .start_phase = tank_u_3d::GamePhase::Playing,
            },
            state_e);

        // Advance past player spawn star & spawn first enemy tank + bullets.
        wope::PlayerInputFrame fire_frame{};
        fire_frame.move_y = -127;
        fire_frame.buttons = tank_u_3d::kInputBtnFire;
        const std::array<wope::PlayerInputFrame, 1> fire_up = {fire_frame};
        for (wope::u32 tick = 0U; tick < 90U; ++tick) {
            sim.advance_tick(tick, fire_up);
            ren.consume_sim_events(sim.drain_sim_events());
            ren.update(1.0F / 60.0F, reg, reg.get<tank_u_3d::TankU3DStateComponent>(state_e));
        }

        const auto& state = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
        ren.render(reg, state);

        // Verify substantial 3D geometry was rasterized.
        if (ren.rasterizer().stats().triangles_rasterized < 300U ||
            ren.rasterizer().stats().pixels_shaded < 30000U) {
            std::fprintf(stderr, "Stage %u rasterized too few tris/px (%u / %u)\n", s,
                         ren.rasterizer().stats().triangles_rasterized,
                         ren.rasterizer().stats().pixels_shaded);
            return 20;
        }

        // Verify top-down perspective foreshortening: South edge (z=26) spans more screen pixels than North edge (z=0).
        wope::Vec2 nw{}, ne{}, sw{}, se{};
        const auto& cam = ren.camera();
        if (!cam.project_to_screen({0.0F, 0.0F, 0.0F}, tank_u_3d::kViewportWidth,
                                   tank_u_3d::kViewportHeight, nw) ||
            !cam.project_to_screen({26.0F, 0.0F, 0.0F}, tank_u_3d::kViewportWidth,
                                   tank_u_3d::kViewportHeight, ne) ||
            !cam.project_to_screen({0.0F, 0.0F, 26.0F}, tank_u_3d::kViewportWidth,
                                   tank_u_3d::kViewportHeight, sw) ||
            !cam.project_to_screen({26.0F, 0.0F, 26.0F}, tank_u_3d::kViewportWidth,
                                   tank_u_3d::kViewportHeight, se)) {
            return 21;
        }
        const wope::f32 north_width = ne.x - nw.x;
        const wope::f32 south_width = se.x - sw.x;
        if (south_width <= north_width * 1.15F || sw.y <= nw.y) {
            std::fprintf(stderr, "Expected perspective foreshortening (south=%.1f vs north=%.1f)\n",
                         south_width, north_width);
            return 22;
        }
        // Entire 26x26 arena corners should remain comfortably within the viewport in default Tactical3D mode.
        if (nw.x < 0.0F || ne.x > static_cast<wope::f32>(tank_u_3d::kViewportWidth) ||
            sw.x < 0.0F || se.x > static_cast<wope::f32>(tank_u_3d::kViewportWidth) ||
            nw.y < 0.0F || sw.y > static_cast<wope::f32>(tank_u_3d::kViewportHeight)) {
            std::fprintf(stderr,
                         "Arena corner outside viewport: NW(%.1f,%.1f) NE(%.1f,%.1f) SW(%.1f,%.1f) SE(%.1f,%.1f)\n",
                         nw.x, nw.y, ne.x, ne.y, sw.x, sw.y, se.x, se.y);
            return 23;
        }

        // Verify opaque output buffer invariant (every pixel alpha == 255).
        const auto& bytes = ren.color_buffer().bytes();
        for (wope::usize i = 3U; i < bytes.size(); i += 4U) {
            if (bytes[i] != 255U) {
                return 24;
            }
        }
    }

    // Verify camera preset cycling produces distinct camera viewpoints.
    const wope::Vec3 eye0 = ren.camera().eye;
    ren.cycle_camera_preset();
    for (int i = 0; i < 60; ++i) {
        ren.update(1.0F / 60.0F, reg, reg.get<tank_u_3d::TankU3DStateComponent>(state_e));
    }
    ren.render(reg, reg.get<tank_u_3d::TankU3DStateComponent>(state_e));
    const wope::Vec3 eye1 = ren.camera().eye;
    if (wope::distance(eye0, eye1) < 2.0F) {
        return 25;
    }

    return 0;
}

int test_simulation_snapshot_determinism() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u_3d::TankU3DStateComponent>(state_e);

    tank_u_3d::TankU3DSimulation sim{reg};
    sim.reset_match(
        tank_u_3d::TankU3DSimConfig{
            .stage_index = 0U,
            .match_seed = tank_u_3d::encode_match_seed(0U, 0x1122334455667700ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = tank_u_3d::GamePhase::StageIntro,
        },
        state_e);

    for (wope::u32 tick = 0U; tick < 200U; ++tick) {
        const std::array<wope::PlayerInputFrame, 2> frame = {
            make_test_tank_input(0U, tick),
            make_test_tank_input(1U, tick),
        };
        sim.advance_tick(tick, frame);
    }

    const auto& st = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    if (st.phase != tank_u_3d::GamePhase::Playing || st.enemies_spawned_count == 0U) {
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

    // Truncated snapshot must fail without partially mutating live state.
    std::vector<wope::u8> truncated(snap.begin(), snap.begin() + 32);
    wope::net::ByteReader bad_reader{truncated};
    if (sim.load_state(bad_reader) || wope::net::compute_simulation_hash(sim) != h2) {
        return 42;
    }

    wope::net::ByteReader reader{snap};
    if (!sim.load_state(reader) || wope::net::compute_simulation_hash(sim) != h1) {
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
        return 44;
    }
    return 0;
}

int test_multiplayer_rollback_zero_desync() {
    constexpr wope::u32 kPeerCount = 3U;
    constexpr wope::u32 kTargetTicks = 480U;
    const std::array<wope::net::PeerId, kPeerCount> peer_ids = {10U, 20U, 30U};

    wope::net::LoopbackNetwork net{wope::net::SimulatedLinkConfig{
        .base_latency_ms = 60U,
        .jitter_ms = 20U,
        .packet_loss_rate = 0.12F,
        .rng_seed = 0x7A3D1122ULL,
    }};

    const wope::net::SessionConfig sess_cfg{
        .max_players = tank_u_3d::kMaxPlayers,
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

    if (!sessions[0]->create_room("TU3D") || !sessions[1]->join_room(peer_ids[0], "TU3D") ||
        !sessions[2]->join_room(peer_ids[0], "TU3D")) {
        return 60;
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
    const wope::u64 match_seed = tank_u_3d::encode_match_seed(1U, 0x7A20263D00ULL);
    if (!sessions[0]->start_match(match_seed)) {
        return 61;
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
        std::unique_ptr<tank_u_3d::TankU3DSimulation> sim{};
        std::unique_ptr<wope::net::RollbackSession> rb{};
    };
    std::array<std::unique_ptr<PeerRig>, kPeerCount> rigs{};
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        const wope::net::RollbackConfig rb_cfg = sessions[p]->build_rollback_config();
        auto rig = std::make_unique<PeerRig>();
        rig->state_e = rig->world.create_entity();
        rig->world.registry().emplace<tank_u_3d::TankU3DStateComponent>(rig->state_e);
        rig->sim = std::make_unique<tank_u_3d::TankU3DSimulation>(rig->world.registry());
        rig->sim->reset_match(
            tank_u_3d::TankU3DSimConfig{
                .stage_index = sessions[p]->stage_id(),
                .match_seed = sessions[p]->match_seed(),
                .is_multiplayer = true,
                .human_count = rb_cfg.player_count,
                .local_player_slot = rb_cfg.local_player_index,
                .start_phase = tank_u_3d::GamePhase::StageIntro,
            },
            rig->state_e);
        rig->rb = std::make_unique<wope::net::RollbackSession>(*rig->sim, *transports[p], rb_cfg);
        rigs[p] = std::move(rig);
    }

    for (wope::u32 iter = 0U; iter < 2200U; ++iter) {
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

    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        const auto& st = rigs[p]->rb->stats();
        if (st.current_tick != kTargetTicks || st.desync_count != 0U) {
            return 62;
        }
    }
    const wope::u64 h0 = wope::net::compute_simulation_hash(*rigs[0]->sim);
    const wope::u64 h1 = wope::net::compute_simulation_hash(*rigs[1]->sim);
    const wope::u64 h2 = wope::net::compute_simulation_hash(*rigs[2]->sim);
    if (h0 != h1 || h0 != h2) {
        return 63;
    }
    return 0;
}

int test_rollback_across_stage_transition() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u_3d::TankU3DStateComponent>(state_e);

    tank_u_3d::TankU3DSimulation sim{reg};
    tank_u_3d::TankU3DRenderer ren{};
    ren.initialize(tank_u_3d::kViewportWidth, tank_u_3d::kViewportHeight);

    sim.reset_match(
        tank_u_3d::TankU3DSimConfig{
            .stage_index = 0U,
            .match_seed = tank_u_3d::encode_match_seed(0U, 0x57A6E03D00ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = tank_u_3d::GamePhase::Playing,
        },
        state_e);

    const std::array<wope::PlayerInputFrame, 2> idle{};
    for (wope::u32 tick = 0U; tick < 50U; ++tick) {
        sim.advance_tick(tick, idle);
    }

    // Mutate a Stage 0 tile to verify tilemap + 3D terrain mesh restoration across rollback.
    auto& state_s0 = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    auto& map_s0 = reg.get<wope::components::TilemapComponent>(state_s0.tilemap_entity);
    const wope::usize probe_idx = 4U * tank_u_3d::kGridSize + 4U;
    const wope::u16 mutated_tile =
        (map_s0.tiles[probe_idx] == static_cast<wope::u16>(tank_u_3d::TileType::Empty))
            ? static_cast<wope::u16>(tank_u_3d::TileType::Steel)
            : static_cast<wope::u16>(tank_u_3d::TileType::Empty);
    map_s0.tiles[probe_idx] = mutated_tile;
    ++state_s0.map_revision;

    const wope::u32 rev_s0 = state_s0.map_revision;
    const wope::u64 hash_s0 = wope::net::compute_simulation_hash(sim);
    std::vector<wope::u8> snap_s0{};
    {
        wope::net::ByteWriter writer{snap_s0};
        sim.save_state(writer);
    }

    // Render Stage 0 (builds cached Stage 0 3D terrain mesh).
    ren.render(reg, state_s0);
    const std::vector<wope::u8> stage0_pixels = ren.color_buffer().bytes();

    // Advance into Stage 1 through the simulation stage transition path.
    state_s0.request_next_stage = true;
    sim.advance_tick(50U, idle);

    const auto& state_s1 = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    if (state_s1.stage_index != 1U || state_s1.map_revision <= rev_s0) {
        return 70;
    }
    const wope::u32 rev_s1 = state_s1.map_revision;

    // Render Stage 1 (rebuilds cached 3D terrain for Stage 1 -> distinct frame).
    ren.render(reg, state_s1);
    if (ren.color_buffer().bytes() == stage0_pixels) {
        return 71;
    }

    // Roll back across the stage boundary to Stage 0 snapshot.
    {
        wope::net::ByteReader reader{snap_s0};
        if (!sim.load_state(reader)) {
            return 72;
        }
    }

    const auto& state_restored = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    if (state_restored.stage_index != 0U || state_restored.map_revision <= rev_s1 ||
        wope::net::compute_simulation_hash(sim) != hash_s0) {
        return 73;
    }
    const auto& map_restored =
        reg.get<wope::components::TilemapComponent>(state_restored.tilemap_entity);
    if (map_restored.tiles[probe_idx] != mutated_tile) {
        return 74;
    }
    const auto stage0_def = tank_u_3d::load_stage(0U);
    if (reg.view<tank_u_3d::ForestTileComponent>().size() != stage0_def.forest_positions.size()) {
        return 75;
    }

    // Re-rendering with the same renderer must detect map_revision bump, rebuild Stage 0 terrain,
    // and match the pre-transition Stage 0 framebuffer byte-for-byte.
    ren.render(reg, state_restored);
    if (ren.color_buffer().bytes() != stage0_pixels) {
        return 76;
    }
    return 0;
}

int test_multiplayer_disconnect_ai_takeover() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u_3d::TankU3DStateComponent>(state_e);

    tank_u_3d::TankU3DSimulation sim{reg};
    sim.reset_match(
        tank_u_3d::TankU3DSimConfig{
            .stage_index = 0U,
            .match_seed = tank_u_3d::encode_match_seed(0U, 0x2233445500ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = tank_u_3d::GamePhase::Playing,
        },
        state_e);

    const std::array<wope::PlayerInputFrame, 2> idle_inputs{};
    for (wope::u32 i = 0U; i < 45U; ++i) {
        sim.advance_tick(i, idle_inputs);
    }
    const auto& st_before = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    const entt::entity p2_before = st_before.player_entities[1];
    if (p2_before == entt::null || !reg.valid(p2_before)) {
        return 80;
    }
    const wope::Vec3 pos_before =
        reg.get<wope::components::TransformComponent>(p2_before).position;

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
        return 81;
    }
    if ((rb.stats().disconnected_mask & 2U) == 0U) {
        return 82;
    }
    const auto& st_after = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    if (!st_after.player_autopilot[1]) {
        return 83;
    }
    const entt::entity p2_after = st_after.player_entities[1];
    if (p2_after != entt::null && reg.valid(p2_after)) {
        const wope::Vec3 pos_after =
            reg.get<wope::components::TransformComponent>(p2_after).position;
        if (std::abs(pos_after.x - pos_before.x) < 1.0F &&
            std::abs(pos_after.y - pos_before.y) < 1.0F) {
            std::fprintf(stderr, "Disconnected P2 tank did not move under autopilot\n");
            return 84;
        }
    }
    return 0;
}

int test_giant_enemy_pursuit_and_catchup_damage() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u_3d::TankU3DStateComponent>(state_e);

    tank_u_3d::TankU3DSimulation sim{reg};
    sim.reset_match(
        tank_u_3d::TankU3DSimConfig{
            .stage_index = 3U,
            .match_seed = 0ULL,
            .is_multiplayer = false,
            .human_count = 1U,
            .local_player_slot = 0U,
            .start_phase = tank_u_3d::GamePhase::Playing,
        },
        state_e);

    const auto& init_st = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    if (!init_st.giant.active || !init_st.giant.alive || init_st.props.empty()) {
        std::fprintf(stderr, "Stage 4 did not spawn Giant Enemy and props\n");
        return 90;
    }

    const std::array<wope::PlayerInputFrame, 1> idle{};
    wope::u32 footstep_events = 0U;
    wope::u32 prop_destroyed_events = 0U;
    wope::u32 brick_destroyed_events = 0U;
    wope::u32 giant_stomp_events = 0U;
    wope::u32 player_destroyed_events = 0U;

    wope::f32 dist_at_t50 = -1.0F;
    wope::f32 prev_sample_dist = -1.0F;
    wope::u32 closing_samples = 0U;
    bool player_damaged = false;

    for (wope::u32 tick = 0U; tick < 540U; ++tick) {
        sim.advance_tick(tick, idle);
        for (const auto& ev : sim.drain_sim_events()) {
            switch (ev.kind) {
                case tank_u_3d::SimEventKind::GiantFootstep:
                    ++footstep_events;
                    break;
                case tank_u_3d::SimEventKind::PropDestroyed:
                    ++prop_destroyed_events;
                    break;
                case tank_u_3d::SimEventKind::BrickDestroyed:
                    ++brick_destroyed_events;
                    break;
                case tank_u_3d::SimEventKind::GiantStomp:
                    ++giant_stomp_events;
                    break;
                case tank_u_3d::SimEventKind::TankDestroyed:
                    if (ev.is_player) {
                        ++player_destroyed_events;
                    }
                    break;
                default:
                    break;
            }
        }

        const auto& st = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
        if (st.player_lives[0] < 3 && st.lives < 3) {
            player_damaged = true;
            break;
        }

        const entt::entity pe = st.player_entities[0];
        if (pe != entt::null && reg.valid(pe) &&
            reg.all_of<wope::components::TransformComponent>(pe)) {
            const auto& ptf = reg.get<wope::components::TransformComponent>(pe);
            const wope::Vec2 pcenter{ptf.position.x + 8.0F, ptf.position.y + 8.0F};
            const wope::f32 dx = pcenter.x - st.giant.sim_pos.x;
            const wope::f32 dy = pcenter.y - st.giant.sim_pos.y;
            const wope::f32 dist = std::sqrt(dx * dx + dy * dy);
            if (tick == 50U) {
                dist_at_t50 = dist;
                prev_sample_dist = dist;
            } else if (tick > 50U && (tick % 20U == 0U) && prev_sample_dist > 25.0F) {
                if (dist < prev_sample_dist - 1.0F) {
                    ++closing_samples;
                }
                prev_sample_dist = dist;
            }
        }
    }

    if (dist_at_t50 <= 40.0F || closing_samples < 3U) {
        std::fprintf(stderr, "Giant Enemy did not actively close distance (d50=%.1f, closing=%u)\n",
                     dist_at_t50, closing_samples);
        return 91;
    }
    if (footstep_events == 0U || prop_destroyed_events == 0U || brick_destroyed_events == 0U) {
        std::fprintf(stderr, "Giant missing footsteps/smashes (steps=%u props=%u bricks=%u)\n",
                     footstep_events, prop_destroyed_events, brick_destroyed_events);
        return 92;
    }
    if (!player_damaged || giant_stomp_events == 0U || player_destroyed_events == 0U) {
        std::fprintf(stderr, "Giant failed to catch up & damage stationary player (dmg=%d stomp=%u dead=%u)\n",
                     static_cast<int>(player_damaged), giant_stomp_events, player_destroyed_events);
        return 93;
    }
    return 0;
}

int test_explosive_barrel_chain_and_giant_damage() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u_3d::TankU3DStateComponent>(state_e);

    tank_u_3d::TankU3DSimulation sim{reg};
    sim.reset_match(
        tank_u_3d::TankU3DSimConfig{
            .stage_index = 3U,
            .match_seed = 0ULL,
            .is_multiplayer = false,
            .human_count = 1U,
            .local_player_slot = 0U,
            .start_phase = tank_u_3d::GamePhase::Playing,
        },
        state_e);

    // Advance until player spawns.
    const std::array<wope::PlayerInputFrame, 1> idle{};
    for (wope::u32 t = 0U; t < 45U; ++t) {
        sim.advance_tick(t, idle);
        (void)sim.drain_sim_events();
    }

    auto& st = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    // Stage 4 props[0] & props[1] are paired West-lane ExplosiveBarrels at (28,52) & (28,68).
    if (st.props.size() < 2U || st.props[0].kind != tank_u_3d::PropKind::ExplosiveBarrel ||
        st.props[1].kind != tank_u_3d::PropKind::ExplosiveBarrel) {
        return 100;
    }

    // Place Giant Enemy right beside the paired barrels, and spawn a player bullet heading into barrel 0.
    const wope::i32 giant_hp_before = st.giant.hp;
    st.giant.sim_pos = {st.props[1].sim_pos.x + 14.0F, st.props[1].sim_pos.y + 4.0F};
    st.giant.stagger_timer = 0.0F;
    const wope::u32 rev_before = st.map_revision;

    const tank_u_3d::BulletComponent shot{
        .sim_id = tank_u_3d::alloc_sim_id(st),
        .dir = tank_u_3d::Direction::Right,
        .speed = 180.0F,
        .from_player = true,
        .steel_piercing = false,
        .owner_sim_id = 0U,
        .owner_player_index = 0U,
        .alive = true,
    };
    (void)tank_u_3d::create_bullet_entity(
        reg, shot, {st.props[0].sim_pos.x - 10.0F, st.props[0].sim_pos.y - 2.0F, 0.0F});

    wope::u32 barrel_explosions = 0U;
    wope::u32 giant_hits = 0U;
    for (wope::u32 t = 45U; t < 55U; ++t) {
        sim.advance_tick(t, idle);
        for (const auto& ev : sim.drain_sim_events()) {
            if (ev.kind == tank_u_3d::SimEventKind::BarrelExplosion) {
                ++barrel_explosions;
            } else if (ev.kind == tank_u_3d::SimEventKind::GiantHit) {
                ++giant_hits;
            }
        }
    }

    if (st.props[0].alive || st.props[1].alive || barrel_explosions < 2U) {
        std::fprintf(stderr, "Paired barrels failed to chain-detonate (explosions=%u)\n",
                     barrel_explosions);
        return 101;
    }
    if (st.giant.hp >= giant_hp_before || st.giant.stagger_timer <= 0.0F || giant_hits == 0U) {
        std::fprintf(stderr, "Barrel blast did not damage/stagger Giant (hp=%d/%d stagger=%.2f)\n",
                     st.giant.hp, giant_hp_before, st.giant.stagger_timer);
        return 102;
    }

    // Verify Stage 4 does NOT end prematurely when escort wave enemies are cleared while Giant lives.
    st.enemies_remaining_to_spawn = 0U;
    {
        std::vector<entt::entity> escorts{};
        for (auto ee : reg.view<tank_u_3d::EnemyTankComponent>()) {
            escorts.push_back(ee);
        }
        for (auto ee : escorts) {
            reg.destroy(ee);
        }
        std::vector<entt::entity> espawns{};
        for (auto se : reg.view<tank_u_3d::SpawnEffectComponent>()) {
            if (!reg.get<tank_u_3d::SpawnEffectComponent>(se).is_player) {
                espawns.push_back(se);
            }
        }
        for (auto se : espawns) {
            reg.destroy(se);
        }
        st.enemies_alive = 0U;
    }
    sim.advance_tick(55U, idle);
    (void)sim.drain_sim_events();
    if (st.phase != tank_u_3d::GamePhase::Playing || !st.giant.alive) {
        std::fprintf(stderr, "Stage 4 ended prematurely while Giant was still alive (phase=%u)\n",
                     static_cast<wope::u32>(st.phase));
        return 104;
    }

    // Also verify killing the Giant Enemy triggers Victory after collapse sequence!
    st.giant.hp = 1;
    st.giant.stagger_timer = 0.0F;
    const tank_u_3d::BulletComponent kill_shot{
        .sim_id = tank_u_3d::alloc_sim_id(st),
        .dir = tank_u_3d::Direction::Right,
        .speed = 200.0F,
        .from_player = true,
        .steel_piercing = true,
        .owner_sim_id = 0U,
        .owner_player_index = 0U,
        .alive = true,
    };
    (void)tank_u_3d::create_bullet_entity(
        reg, kill_shot, {st.giant.sim_pos.x - 4.0F, st.giant.sim_pos.y - 2.0F, 0.0F});

    bool saw_giant_destroyed = false;
    for (wope::u32 t = 56U; t < 185U; ++t) {
        sim.advance_tick(t, idle);
        for (const auto& ev : sim.drain_sim_events()) {
            if (ev.kind == tank_u_3d::SimEventKind::GiantDestroyed) {
                saw_giant_destroyed = true;
            }
        }
        if (st.phase == tank_u_3d::GamePhase::Victory) {
            break;
        }
    }
    if (!saw_giant_destroyed || st.phase != tank_u_3d::GamePhase::Victory) {
        std::fprintf(stderr, "Defeating Giant did not clear Stage 4 (destroyed=%d phase=%u)\n",
                     static_cast<int>(saw_giant_destroyed), static_cast<wope::u32>(st.phase));
        return 103;
    }
    (void)rev_before;
    return 0;
}

int test_stage4_giant_and_props_snapshot_determinism() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u_3d::TankU3DStateComponent>(state_e);

    tank_u_3d::TankU3DSimulation sim{reg};
    sim.reset_match(
        tank_u_3d::TankU3DSimConfig{
            .stage_index = 3U,
            .match_seed = tank_u_3d::encode_match_seed(3U, 0x9988776655443300ULL),
            .is_multiplayer = true,
            .human_count = 2U,
            .local_player_slot = 0U,
            .start_phase = tank_u_3d::GamePhase::Playing,
        },
        state_e);

    for (wope::u32 tick = 0U; tick < 160U; ++tick) {
        const std::array<wope::PlayerInputFrame, 2> frame = {
            make_test_tank_input(0U, tick),
            make_test_tank_input(1U, tick),
        };
        sim.advance_tick(tick, frame);
    }

    const auto& st_mid = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    if (!st_mid.giant.active || st_mid.props.empty()) {
        return 110;
    }
    const wope::Vec2 giant_pos_mid = st_mid.giant.sim_pos;
    const wope::f32 giant_gait_mid = st_mid.giant.gait_phase;

    std::vector<wope::u8> snap{};
    {
        wope::net::ByteWriter writer{snap};
        sim.save_state(writer);
    }
    const wope::u64 h1 = wope::net::compute_simulation_hash(sim);

    for (wope::u32 tick = 160U; tick < 280U; ++tick) {
        const std::array<wope::PlayerInputFrame, 2> frame = {
            make_test_tank_input(0U, tick),
            make_test_tank_input(1U, tick),
        };
        sim.advance_tick(tick, frame);
    }
    const wope::u64 h2 = wope::net::compute_simulation_hash(sim);
    if (h2 == h1) {
        return 111;
    }

    {
        wope::net::ByteReader reader{snap};
        if (!sim.load_state(reader) || wope::net::compute_simulation_hash(sim) != h1) {
            return 112;
        }
    }
    const auto& st_restored = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    if (st_restored.giant.sim_pos.x != giant_pos_mid.x ||
        st_restored.giant.sim_pos.y != giant_pos_mid.y ||
        st_restored.giant.gait_phase != giant_gait_mid) {
        return 113;
    }

    for (wope::u32 tick = 160U; tick < 280U; ++tick) {
        const std::array<wope::PlayerInputFrame, 2> frame = {
            make_test_tank_input(0U, tick),
            make_test_tank_input(1U, tick),
        };
        sim.advance_tick(tick, frame);
    }
    if (wope::net::compute_simulation_hash(sim) != h2) {
        return 114;
    }
    return 0;
}

int test_stage4_headless_rendering_and_vfx() {
    wope::ecs::World world{};
    auto& reg = world.registry();
    const auto state_e = world.create_entity();
    reg.emplace<tank_u_3d::TankU3DStateComponent>(state_e);

    tank_u_3d::TankU3DSimulation sim{reg};
    tank_u_3d::TankU3DRenderer ren{};
    ren.initialize(tank_u_3d::kViewportWidth, tank_u_3d::kViewportHeight);

    sim.reset_match(
        tank_u_3d::TankU3DSimConfig{
            .stage_index = 3U,
            .match_seed = 0ULL,
            .is_multiplayer = false,
            .human_count = 1U,
            .local_player_slot = 0U,
            .start_phase = tank_u_3d::GamePhase::Playing,
        },
        state_e);

    wope::PlayerInputFrame fire_up{};
    fire_up.move_y = -127;
    fire_up.buttons = tank_u_3d::kInputBtnFire;
    const std::array<wope::PlayerInputFrame, 1> inputs = {fire_up};

    for (wope::u32 tick = 0U; tick < 180U; ++tick) {
        sim.advance_tick(tick, inputs);
        ren.consume_sim_events(sim.drain_sim_events());
        ren.update(1.0F / 60.0F, reg, reg.get<tank_u_3d::TankU3DStateComponent>(state_e));
    }

    const auto& st = reg.get<tank_u_3d::TankU3DStateComponent>(state_e);
    ren.render(reg, st);

    if (ren.rasterizer().stats().triangles_rasterized < 600U) {
        std::fprintf(stderr, "Stage 4 rasterized too few triangles (%u)\n",
                     ren.rasterizer().stats().triangles_rasterized);
        return 120;
    }
    if (ren.active_particle_count() == 0U || ren.active_decal_count() == 0U) {
        std::fprintf(stderr, "Stage 4 missing smoke/debris particles or decals (p=%zu d=%zu)\n",
                     ren.active_particle_count(), ren.active_decal_count());
        return 121;
    }
    if (ren.pursuit_danger_01() <= 0.05F) {
        std::fprintf(stderr, "Stage 4 pursuit danger did not rise as Giant closed in (%.3f)\n",
                     ren.pursuit_danger_01());
        return 122;
    }

    // Strict opaque RGBA invariant (a == 255) & zero NaNs in Z-buffer.
    const auto& bytes = ren.color_buffer().bytes();
    for (wope::usize i = 3U; i < bytes.size(); i += 4U) {
        if (bytes[i] != 255U) {
            return 123;
        }
    }
    for (wope::f32 d : ren.rasterizer().depth_buffer()) {
        if (!std::isfinite(d)) {
            return 124;
        }
    }

    // Verify TankU3DRenderer clears decals, destructions, shockwaves, and particles on StageStart.
    const std::array<tank_u_3d::SimEvent, 1> stage_start_ev = {{
        tank_u_3d::SimEvent{.kind = tank_u_3d::SimEventKind::StageStart, .value = 0U},
    }};
    ren.consume_sim_events(stage_start_ev);
    if (ren.active_particle_count() != 0U || ren.active_decal_count() != 0U ||
        ren.active_destruction_count() != 0U || ren.active_shockwave_count() != 0U) {
        std::fprintf(stderr, "Renderer did not clear FX on StageStart\n");
        return 125;
    }

    // Re-populate FX on Stage 4, then change stage_index (as in rollback across stage boundary)
    // and verify update() clears stale FX automatically.
    const std::array<tank_u_3d::SimEvent, 1> brick_ev = {{
        tank_u_3d::SimEvent{.kind = tank_u_3d::SimEventKind::BrickDestroyed,
                            .sim_pos = {96.0F, 96.0F}},
    }};
    ren.consume_sim_events(brick_ev);
    if (ren.active_decal_count() == 0U || ren.active_destruction_count() == 0U) {
        return 126;
    }
    sim.advance_to_stage(0U, false);
    (void)sim.drain_sim_events();  // Intentionally drop StageStart to test stage_index fallback!
    ren.update(1.0F / 60.0F, reg, reg.get<tank_u_3d::TankU3DStateComponent>(state_e));
    if (ren.active_particle_count() != 0U || ren.active_decal_count() != 0U ||
        ren.active_destruction_count() != 0U || ren.active_shockwave_count() != 0U) {
        std::fprintf(stderr, "Renderer did not clear FX on stage_index transition in update()\n");
        return 127;
    }
    return 0;
}

}  // namespace

int main() {
    if (const int rc = test_stages_and_3d_assets(); rc != 0) {
        return rc;
    }
    if (const int rc = test_3d_perspective_rendering_all_stages(); rc != 0) {
        return rc;
    }
    if (const int rc = test_simulation_snapshot_determinism(); rc != 0) {
        return rc;
    }
    if (const int rc = test_multiplayer_rollback_zero_desync(); rc != 0) {
        return rc;
    }
    if (const int rc = test_rollback_across_stage_transition(); rc != 0) {
        return rc;
    }
    if (const int rc = test_multiplayer_disconnect_ai_takeover(); rc != 0) {
        return rc;
    }
    if (const int rc = test_giant_enemy_pursuit_and_catchup_damage(); rc != 0) {
        return rc;
    }
    if (const int rc = test_explosive_barrel_chain_and_giant_damage(); rc != 0) {
        return rc;
    }
    if (const int rc = test_stage4_giant_and_props_snapshot_determinism(); rc != 0) {
        return rc;
    }
    if (const int rc = test_stage4_headless_rendering_and_vfx(); rc != 0) {
        return rc;
    }
    return 0;
}
