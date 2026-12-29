#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <entt/entity/registry.hpp>
#include <memory>

#include "f1_3d_assets.hpp"
#include "f1_3d_renderer.hpp"
#include "f1_3d_types.hpp"
#include "f1_components.hpp"
#include "f1_simulation.hpp"
#include "f1_tracks.hpp"
#include "f1_types.hpp"
#include "wope/core/events.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/net/loopback_transport.hpp"
#include "wope/net/rollback_session.hpp"
#include "wope/net/session_manager.hpp"

namespace {

int g_failures = 0;

void check(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL [%s:%d]: %s\n", file, line, expr);
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __FILE__, __LINE__)

struct HeadlessRaceFixture {
    entt::registry reg{};
    wope::EventBus events{};
    f1_racer::TrackData track{};
    entt::entity state_e{entt::null};
    std::array<entt::entity, f1_racer::kCarCount> cars{};
    f1_racer::F1Simulation sim{reg, events};

    void setup(f1_racer::CircuitId cid, f1_racer::WeatherType weather,
               f1_racer::RacePhase phase = f1_racer::RacePhase::Racing, bool is_mp = false,
               wope::u32 human_count = 1U, wope::u32 local_slot = 0U,
               wope::u64 seed = 0x12345678ULL) {
        reg.clear();
        track = f1_racer::build_track(cid);
        state_e = reg.create();
        auto& st = reg.emplace<f1_racer::RaceStateComponent>(state_e);
        st.circuit_id = cid;
        st.weather = weather;
        st.phase = phase;
        st.is_multiplayer = is_mp;
        st.human_count = human_count;
        st.local_car_index = local_slot;
        st.destructibles_broken.assign(track.destructibles.size(), 0U);
        st.rng = wope::DeterministicRng{seed ^ 0xA5A55A5AF1C4ULL};

        const auto& roster = f1_racer::get_driver_roster();
        for (wope::u32 i = 0U; i < f1_racer::kCarCount; ++i) {
            const auto& slot = track.grid_slots[i];
            const auto& prof = roster[i];
            const auto e = reg.create();
            cars[i] = e;
            reg.emplace<wope::components::TransformComponent>(
                e,
                wope::components::TransformComponent{.position = {slot.pos.x, slot.pos.y, 0.0F}});
            reg.emplace<f1_racer::CarIdentityComponent>(
                e, f1_racer::CarIdentityComponent{
                       .car_index = i,
                       .livery_index = prof.livery_index,
                       .is_player = (i == local_slot),
                       .is_human = is_mp ? (i < human_count) : (i == local_slot),
                   });
            reg.emplace<f1_racer::CarInputComponent>(e);
            reg.emplace<f1_racer::CarPhysicsComponent>(
                e, f1_racer::CarPhysicsComponent{.heading = slot.heading});
            reg.emplace<f1_racer::AIControllerComponent>(
                e, f1_racer::AIControllerComponent{
                       .pace = prof.ai_pace,
                       .aggression = prof.ai_aggression,
                       .preferred_lane = prof.preferred_lane,
                       .lap_pace_variance = 0.985F + st.rng.next_unit_f32() * 0.03F,
                   });
            reg.emplace<f1_racer::RacerTimingComponent>(
                e, f1_racer::RacerTimingComponent{
                       .prev_spline_s = slot.spline_s,
                       .curr_spline_s = slot.spline_s,
                       .position = i + 1U,
                   });
            st.standings[i] = i;
        }

        sim.reset(
            f1_racer::F1SimConfig{
                .circuit_id = cid,
                .match_seed = seed,
                .is_multiplayer = is_mp,
                .human_count = human_count,
                .local_player_slot = local_slot,
                .total_laps = f1_racer::kTotalLaps,
            },
            &track, state_e, cars);
    }
};

void test_asset_library_and_all_12_circuits() {
    const auto lib = f1_racer_3d::build_f1_asset_library_3d();
    CHECK(lib.textures.skyscraper.valid());
    CHECK(lib.textures.grandstand.valid());
    CHECK(lib.textures.pit_garage.valid());
    CHECK(lib.textures.barrier.valid());
    CHECK(lib.textures.bridge_rail.valid());

    for (wope::usize i = 0U; i < f1_racer::kCarCount; ++i) {
        CHECK(!lib.cars[i].chassis.empty());
        CHECK(!lib.cars[i].rear_wing_flap.empty());
        CHECK(!lib.cars[i].driver_helmet.empty());
        CHECK(!lib.cars[i].rear_light.empty());
        CHECK(!lib.cars[i].brake_glow.empty());
        CHECK(!lib.cars[i].wheel_front.empty());
        CHECK(!lib.cars[i].wheel_rear.empty());
        CHECK(!lib.cars[i].ers_flame.empty());
        CHECK(!lib.cars[i].wreck.empty());
    }

    CHECK(!lib.grandstand_structure.empty());
    CHECK(!lib.grandstand_tiers.empty());
    CHECK(!lib.pit_garage_walls.empty());
    CHECK(!lib.pit_garage_roof.empty());
    CHECK(!lib.bridge_pylon.empty());
    CHECK(!lib.tree_oak.empty());
    CHECK(!lib.tree_pine.empty());
    CHECK(!lib.tree_snow_pine.empty());
    CHECK(!lib.tree_palm.empty());
    CHECK(!lib.tree_cactus.empty());
    CHECK(!lib.city_tower_shaft.empty());
    CHECK(!lib.city_tower_roof_helipad.empty());
    CHECK(!lib.city_tower_roof_penthouse.empty());
    CHECK(!lib.village_cottage.empty());
    CHECK(!lib.beach_hut.empty());
    CHECK(!lib.desert_mesa.empty());
    CHECK(!lib.mountain_peak.empty());
    CHECK(!lib.volcano_spire.empty());
    CHECK(!lib.cloud_puff.empty());
    CHECK(!lib.planet_body.empty());
    CHECK(!lib.planet_ring.empty());
    CHECK(!lib.park_fountain.empty());
    CHECK(!lib.park_fountain_spray.empty());
    CHECK(!lib.windmill_tower.empty());
    CHECK(!lib.windmill_sails.empty());
    CHECK(!lib.lighthouse.empty());
    CHECK(!lib.lighthouse_lamp.empty());
    CHECK(!lib.lighthouse_beam.empty());
    CHECK(!lib.volcano_vent.empty());
    CHECK(!lib.volcano_vent_lava.empty());
    CHECK(!lib.cloud_temple.empty());
    CHECK(!lib.asteroid.empty());
    CHECK(!lib.igloo.empty());
    CHECK(!lib.alpine_chalet.empty());
    CHECK(!lib.prop_cone.empty());
    CHECK(!lib.prop_bollard.empty());
    CHECK(!lib.prop_crate.empty());
    CHECK(!lib.prop_cluster.empty());
    CHECK(!lib.prop_tire_stack.empty());
    CHECK(!lib.prop_sponsor_board.empty());
    CHECK(!lib.prop_fuel_drum.empty());
    CHECK(!lib.unit_cube.empty());

    // Build all 12 3D circuits across all 3 Cups and verify rich 7-kind destructible placement.
    for (wope::u32 id = 0U; id < static_cast<wope::u32>(f1_racer::CircuitId::Count); ++id) {
        const auto cid = static_cast<f1_racer::CircuitId>(id);
        const auto track = f1_racer::build_track(cid);
        CHECK(track.destructibles.size() >= 48U);
        std::array<wope::u32, f1_racer::kDestructibleKindCount> kind_counts{};
        bool any_on_road = false;
        for (const auto& prop : track.destructibles) {
            CHECK(prop.kind < f1_racer::kDestructibleKindCount);
            if (prop.kind < f1_racer::kDestructibleKindCount) {
                ++kind_counts[prop.kind];
            }
            const auto surf = track.sample_at(prop.pos, prop.layer).surface;
            if (surf == f1_racer::SurfaceType::Asphalt || surf == f1_racer::SurfaceType::Ice) {
                any_on_road = true;
            }
        }
        CHECK(!any_on_road);
        for (wope::u8 k = 0U; k < f1_racer::kDestructibleKindCount; ++k) {
            CHECK(kind_counts[k] > 0U);
        }

        const auto weather = static_cast<f1_racer::WeatherType>(id % 3U);
        const auto scene = f1_racer_3d::build_circuit_scene_3d(track, weather);
        CHECK(scene.ground_texture.valid());
        CHECK(scene.ground_texture.width() == f1_racer::kTrackWidth);
        CHECK(scene.ground_texture.height() == f1_racer::kTrackHeight);
        CHECK(!scene.ground_mesh.empty());
        CHECK(!scene.barriers_mesh.empty());
        CHECK(!scene.gantry_mesh.empty());
        CHECK(!scene.props.empty());
        if (cid == f1_racer::CircuitId::Islands) {
            CHECK(!scene.bridges_mesh.empty());
        }
    }
}

void test_3d_rendering_perspective_and_cameras() {
    CHECK(f1_racer_3d::kScreenWidth == 640U);
    CHECK(f1_racer_3d::kScreenHeight == 480U);
    CHECK(f1_racer_3d::kWindowScale == 2U);
    CHECK(f1_racer_3d::kViewportWidth == 640U);
    CHECK(f1_racer_3d::kViewportHeight == 456U);

    f1_racer_3d::F1Racer3DRenderer ren{};
    ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
    CHECK(ren.rasterizer().color_buffer().width() == f1_racer_3d::kViewportWidth);
    CHECK(ren.rasterizer().color_buffer().height() == f1_racer_3d::kViewportHeight);

    const std::array<f1_racer::CircuitId, 5> sample_circuits = {
        f1_racer::CircuitId::Monza,   f1_racer::CircuitId::Monaco,
        f1_racer::CircuitId::Islands, f1_racer::CircuitId::Volcano,
        f1_racer::CircuitId::Galaxy,
    };

    for (const auto cid : sample_circuits) {
        HeadlessRaceFixture fix{};
        fix.setup(cid, f1_racer::WeatherType::Sunshine, f1_racer::RacePhase::GridCountdown, false,
                  1U, f1_racer::kPlayerStartSlot);
        ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);
        auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
        st.lights_lit = 3U;
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, fix.cars[f1_racer::kPlayerStartSlot]);
        ren.render(fix.reg, fix.track, st, fix.cars[f1_racer::kPlayerStartSlot]);

        const auto& stats = ren.rasterizer().stats();
        CHECK(stats.triangles_rasterized > 300U);
        CHECK(stats.pixels_shaded > 70000U);

        // Verify cutout-only invariant: every color buffer pixel is opaque (alpha == 255).
        const auto& cbuf = ren.rasterizer().color_buffer();
        const wope::u8* px = cbuf.data();
        bool all_opaque = true;
        for (wope::usize i = 3U; i < cbuf.bytes().size(); i += 4U) {
            if (px[i] != 255U) {
                all_opaque = false;
                break;
            }
        }
        CHECK(all_opaque);
    }

    // Verify true top-down perspective foreshortening: closer +Z edge spans more screen pixels than farther -Z edge.
    const auto cam = ren.camera_rig().build_camera();
    const wope::Vec3 focus = ren.camera_rig().current_focus();
    wope::Vec2 far_l{};
    wope::Vec2 far_r{};
    wope::Vec2 near_l{};
    wope::Vec2 near_r{};
    CHECK(cam.project_to_screen(focus + wope::Vec3{-4.0F, 0.0F, -6.0F},
                                f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight, far_l));
    CHECK(cam.project_to_screen(focus + wope::Vec3{4.0F, 0.0F, -6.0F},
                                f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight, far_r));
    CHECK(cam.project_to_screen(focus + wope::Vec3{-4.0F, 0.0F, 6.0F},
                                f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight, near_l));
    CHECK(cam.project_to_screen(focus + wope::Vec3{4.0F, 0.0F, 6.0F},
                                f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight, near_r));
    CHECK((near_r.x - near_l.x) > (far_r.x - far_l.x) + 4.0F);

    // Camera preset cycling & zoom clamping.
    CHECK(ren.camera_preset() == f1_racer_3d::CameraViewPreset3D::BroadcastTilt);
    ren.cycle_camera_preset();
    CHECK(ren.camera_preset() == f1_racer_3d::CameraViewPreset3D::TacticalHigh);
    ren.cycle_camera_preset();
    CHECK(ren.camera_preset() == f1_racer_3d::CameraViewPreset3D::DynamicChase);
    ren.cycle_camera_preset();
    CHECK(ren.camera_preset() == f1_racer_3d::CameraViewPreset3D::BroadcastTilt);
    ren.set_zoom(0.1F);
    CHECK(ren.zoom() >= f1_racer::kMinCameraZoom);
    ren.set_zoom(9.0F);
    CHECK(ren.zoom() <= f1_racer::kMaxCameraZoom);
}

void test_3d_fx_and_rollback_determinism() {
    // 1. Verify active race produces 3D particles on ERS + car explosion.
    HeadlessRaceFixture fix{};
    fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Rain, f1_racer::RacePhase::Racing,
              false, 1U, f1_racer::kPlayerStartSlot);
    f1_racer_3d::F1Racer3DRenderer ren{};
    ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
    ren.load_circuit(fix.track, f1_racer::WeatherType::Rain, true);

    wope::PlayerInputFrame gas{};
    gas.buttons = f1_racer::kInputBtnGas | f1_racer::kInputBtnErs;
    auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
    for (wope::u32 tick = 0U; tick < 90U; ++tick) {
        fix.sim.advance_tick(tick, std::span<const wope::PlayerInputFrame>(&gas, 1U));
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, fix.cars[f1_racer::kPlayerStartSlot]);
    }
    CHECK(ren.active_particle_count() > 0U);

    // Trigger car destruction & verify 3D fireball/debris burst renders cleanly.
    auto& p_phys = fix.reg.get<f1_racer::CarPhysicsComponent>(fix.cars[f1_racer::kPlayerStartSlot]);
    p_phys.destroyed = true;
    p_phys.explosion_timer = f1_racer::kExplosionDuration * 0.9F;
    ren.update(1.0F / 60.0F, fix.reg, fix.track, st, fix.cars[f1_racer::kPlayerStartSlot]);
    ren.render(fix.reg, fix.track, st, fix.cars[f1_racer::kPlayerStartSlot]);
    CHECK(ren.active_particle_count() >= 15U);

    // 2. Verify 2-peer GGPO rollback simulation stays bit-exact (zero desync) under latency/loss.
    constexpr wope::u32 kPeerCount = 2U;
    constexpr wope::u32 kTargetTicks = 240U;
    const std::array<wope::net::PeerId, kPeerCount> peer_ids = {10U, 20U};
    wope::net::LoopbackNetwork net{wope::net::SimulatedLinkConfig{
        .base_latency_ms = 45U,
        .jitter_ms = 12U,
        .packet_loss_rate = 0.08F,
        .rng_seed = 0xF13D5555ULL,
    }};
    const wope::net::SessionConfig sess_cfg{
        .max_players = f1_racer::kCarCount,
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

    CHECK(sessions[0]->create_room("F13D"));
    CHECK(sessions[1]->join_room(peer_ids[0], "F13D"));
    for (wope::u32 step = 0U; step < 240U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->occupied_count() == kPeerCount &&
            sessions[1]->state() == wope::net::SessionState::Lobby) {
            break;
        }
    }
    sessions[0]->set_lobby_stage(static_cast<wope::u32>(f1_racer::CircuitId::Monaco));
    sessions[0]->set_local_ready(true);
    sessions[1]->set_local_ready(true);
    for (wope::u32 step = 0U; step < 240U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->all_ready()) {
            break;
        }
    }
    const wope::u64 seed =
        f1_racer::encode_match_seed(f1_racer::CircuitId::Monaco, 0xCAFEBABE00ULL);
    CHECK(sessions[0]->start_match(seed));
    for (wope::u32 step = 0U; step < 240U; ++step) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            sessions[p]->update(0.016F);
        }
        if (sessions[0]->state() == wope::net::SessionState::InGame &&
            sessions[1]->state() == wope::net::SessionState::InGame) {
            break;
        }
    }

    std::array<std::unique_ptr<HeadlessRaceFixture>, kPeerCount> fixtures{};
    std::array<std::unique_ptr<wope::net::RollbackSession>, kPeerCount> rbs{};
    for (wope::u32 p = 0U; p < kPeerCount; ++p) {
        const auto rb_cfg = sessions[p]->build_rollback_config();
        fixtures[p] = std::make_unique<HeadlessRaceFixture>();
        fixtures[p]->setup(f1_racer::CircuitId::Monaco, f1_racer::WeatherType::Sunshine,
                           f1_racer::RacePhase::Racing, true, rb_cfg.player_count,
                           rb_cfg.local_player_index, seed);
        rbs[p] = std::make_unique<wope::net::RollbackSession>(fixtures[p]->sim, *transports[p],
                                                              rb_cfg);
    }

    for (wope::u32 iter = 0U; iter < 1500U; ++iter) {
        net.advance_time_ms(16U);
        bool all_done = true;
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            const wope::u32 cur = rbs[p]->stats().current_tick;
            if (cur < kTargetTicks) {
                all_done = false;
                wope::PlayerInputFrame in{};
                in.buttons = f1_racer::kInputBtnGas;
                in.move_x = ((cur + p * 7U) % 40U < 12U) ? 80 : 0;
                (void)rbs[p]->advance_frame(in);
            } else {
                rbs[p]->poll_network();
            }
        }
        if (all_done) {
            break;
        }
    }
    for (wope::u32 flush = 0U; flush < 30U; ++flush) {
        net.advance_time_ms(16U);
        for (wope::u32 p = 0U; p < kPeerCount; ++p) {
            rbs[p]->poll_network();
        }
    }

    CHECK(rbs[0]->stats().current_tick == kTargetTicks);
    CHECK(rbs[1]->stats().current_tick == kTargetTicks);
    CHECK(rbs[0]->stats().desync_count == 0U);
    CHECK(rbs[1]->stats().desync_count == 0U);
    CHECK(wope::net::compute_simulation_hash(fixtures[0]->sim) ==
          wope::net::compute_simulation_hash(fixtures[1]->sim));
}

void test_pause_freeze_lightning_and_ai_takeover() {
    HeadlessRaceFixture fix{};
    fix.setup(f1_racer::CircuitId::Monaco, f1_racer::WeatherType::Rain, f1_racer::RacePhase::Racing,
              true, 2U, 0U, 0x55667788ULL);
    f1_racer_3d::F1Racer3DRenderer ren{};
    ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
    ren.load_circuit(fix.track, f1_racer::WeatherType::Rain, true);
    ren.set_camera_preset(f1_racer_3d::CameraViewPreset3D::DynamicChase, true);
    ren.set_zoom(f1_racer::kMinCameraZoom);

    auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
    ren.update(1.0F / 60.0F, fix.reg, fix.track, st, fix.cars[0]);
    const wope::f32 clock_before_pause = ren.visual_clock();
    CHECK(clock_before_pause > 0.0F);

    // Pause freezes visual clock while still allowing safe 3D rendering with out-of-range lightning values.
    st.phase = f1_racer::RacePhase::Paused;
    ren.set_lightning_flash(5.0F);
    ren.update(0.5F, fix.reg, fix.track, st, fix.cars[0]);
    CHECK(std::abs(ren.visual_clock() - clock_before_pause) < 1.0e-6F);
    ren.render(fix.reg, fix.track, st, fix.cars[0]);
    CHECK(ren.rasterizer().stats().triangles_rasterized > 300U);

    ren.set_lightning_flash(-2.0F);
    ren.render(fix.reg, fix.track, st, fix.cars[0]);
    const auto& cbuf = ren.rasterizer().color_buffer();
    CHECK(cbuf.bytes()[3U] == 255U);

    // Resume and simulate peer 1 disconnect -> AI autopilot takes over and drives forward cleanly.
    st.phase = f1_racer::RacePhase::Racing;
    const wope::Vec3 p1_start =
        fix.reg.get<wope::components::TransformComponent>(fix.cars[1]).position;
    std::array<wope::PlayerInputFrame, 2> frames{};
    frames[0].buttons = f1_racer::kInputBtnGas;
    frames[1].buttons = 0U;  // Disconnected peer sends empty input; AI autopilot drives it.
    for (wope::u32 tick = 0U; tick < 90U; ++tick) {
        wope::net::TickContext ctx{};
        ctx.tick = tick;
        ctx.disconnected_mask = (1U << 1U);
        fix.sim.advance_tick_with_context(ctx, frames);
    }
    const wope::Vec3 p1_end =
        fix.reg.get<wope::components::TransformComponent>(fix.cars[1]).position;
    const wope::f32 moved_dist =
        wope::distance(wope::Vec2{p1_start.x, p1_start.y}, wope::Vec2{p1_end.x, p1_end.y});
    CHECK(moved_dist > 25.0F);
}

void test_3d_overpass_bridges_and_ramps() {
    // Non-overpass, non-bridge circuit should have empty overpass meshes.
    {
        const auto monza = f1_racer::build_track(f1_racer::CircuitId::Monza);
        CHECK(!monza.has_overpass);
        const auto scene =
            f1_racer_3d::build_circuit_scene_3d(monza, f1_racer::WeatherType::Sunshine);
        CHECK(scene.bridge_deck_mesh.empty());
        CHECK(scene.overpass_mesh.empty());
        CHECK(scene.overpass_rails_mesh.empty());
    }

    // Verify Rain weather darkens elevated overpass deck asphalt compared to Sunshine.
    {
        const auto suzuka = f1_racer::build_track(f1_racer::CircuitId::Suzuka);
        const auto sun_scene =
            f1_racer_3d::build_circuit_scene_3d(suzuka, f1_racer::WeatherType::Sunshine);
        const auto rain_scene =
            f1_racer_3d::build_circuit_scene_3d(suzuka, f1_racer::WeatherType::Rain);
        CHECK(!sun_scene.overpass_mesh.empty());
        CHECK(sun_scene.overpass_mesh.vertices.size() == rain_scene.overpass_mesh.vertices.size());
        wope::u64 sun_luma = 0ULL;
        wope::u64 rain_luma = 0ULL;
        for (wope::usize i = 0U; i < sun_scene.overpass_mesh.vertices.size(); ++i) {
            const auto& vs = sun_scene.overpass_mesh.vertices[i];
            const auto& vr = rain_scene.overpass_mesh.vertices[i];
            if (vs.normal.y > 0.5F && vs.position.y >= f1_racer_3d::kOverpassDeckY - 0.05F) {
                sun_luma += static_cast<wope::u64>(vs.color.r) + vs.color.g + vs.color.b;
                rain_luma += static_cast<wope::u64>(vr.color.r) + vr.color.g + vr.color.b;
            }
        }
        CHECK(sun_luma > 0ULL);
        CHECK(rain_luma < sun_luma);
    }

    const std::array<f1_racer::CircuitId, 3> overpass_circuits = {
        f1_racer::CircuitId::Suzuka,
        f1_racer::CircuitId::Islands,
        f1_racer::CircuitId::Clouds,
    };

    f1_racer_3d::F1Racer3DRenderer ren{};
    ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);

    for (const auto cid : overpass_circuits) {
        HeadlessRaceFixture fix{};
        fix.setup(cid, f1_racer::WeatherType::Sunshine, f1_racer::RacePhase::Racing, false, 1U,
                  0U);
        CHECK(fix.track.has_overpass);

        ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);
        const auto& scene = ren.circuit_scene();
        CHECK(!scene.overpass_mesh.empty());
        CHECK(!scene.overpass_rails_mesh.empty());
        if (cid == f1_racer::CircuitId::Islands) {
            CHECK(!scene.bridge_deck_mesh.empty());
            CHECK(!scene.bridges_mesh.empty());
        } else {
            CHECK(scene.bridge_deck_mesh.empty());
        }

        wope::f32 max_deck_y = 0.0F;
        for (const auto& v : scene.overpass_mesh.vertices) {
            max_deck_y = std::max(max_deck_y, v.position.y);
        }
        CHECK(max_deck_y >= f1_racer_3d::kOverpassDeckY - 0.001F);

        // Locate crossing, uphill ramp, and downhill ramp samples.
        const wope::usize n = fix.track.samples.size();
        wope::usize best_ov = 0U;
        wope::usize best_gr = 0U;
        wope::f32 best_d2 = 1.0e30F;
        wope::usize ramp_up = 0U;
        wope::usize ramp_dn = 0U;
        bool found_up = false;
        bool found_dn = false;
        for (wope::usize i = 0U; i < n; ++i) {
            const auto& a = fix.track.samples[i];
            const auto& nxt = fix.track.samples[(i + 1U) % n];
            if (!found_up && a.elevation > 0.20F && a.elevation < 0.75F &&
                nxt.elevation > a.elevation) {
                ramp_up = i;
                found_up = true;
            }
            if (!found_dn && a.elevation > 0.20F && a.elevation < 0.75F &&
                nxt.elevation < a.elevation) {
                ramp_dn = i;
                found_dn = true;
            }
            if (a.layer != f1_racer::kTrackLayerOverpass || a.elevation < 0.95F) {
                continue;
            }
            for (wope::usize j = 0U; j < n; ++j) {
                const auto& b = fix.track.samples[j];
                if (b.layer != f1_racer::kTrackLayerGround || b.elevation > 0.05F) {
                    continue;
                }
                const wope::f32 d2 = wope::distance_sq(a.pos, b.pos);
                if (d2 < best_d2) {
                    best_d2 = d2;
                    best_ov = i;
                    best_gr = j;
                }
            }
        }
        CHECK(found_up);
        CHECK(found_dn);

        const auto& ov = fix.track.samples[best_ov];
        const auto& gr = fix.track.samples[best_gr];
        const auto& ru = fix.track.samples[ramp_up];
        const auto& rd = fix.track.samples[ramp_dn];

        // Layer 1 overpass sits cleanly above Layer 0 underpass at the crossing.
        const wope::f32 y_over = f1_racer_3d::world_deck_y(
            fix.track, ov.pos, f1_racer::kTrackLayerOverpass);
        const wope::f32 y_under = f1_racer_3d::world_deck_y(
            fix.track, gr.pos, f1_racer::kTrackLayerGround);
        CHECK(y_over >= f1_racer_3d::kOverpassDeckY - 0.05F);
        CHECK(y_under <= f1_racer_3d::kBridgeDeckY + 0.05F);
        CHECK((y_over - y_under) >= 1.90F);

        // Ramp pitch tilts nose UP when climbing and DOWN when descending.
        wope::f32 pitch_up = 0.0F;
        wope::f32 pitch_dn = 0.0F;
        const wope::f32 h_up = std::atan2(ru.tangent.y, ru.tangent.x);
        const wope::f32 h_dn = std::atan2(rd.tangent.y, rd.tangent.x);
        const wope::f32 y_ru = f1_racer_3d::world_deck_y(
            fix.track, ru.pos, f1_racer::kTrackLayerOverpass, &pitch_up, h_up);
        const wope::f32 y_rd = f1_racer_3d::world_deck_y(
            fix.track, rd.pos, f1_racer::kTrackLayerOverpass, &pitch_dn, h_dn);
        CHECK(y_ru > 0.25F && y_ru < f1_racer_3d::kOverpassDeckY);
        CHECK(y_rd > 0.25F && y_rd < f1_racer_3d::kOverpassDeckY);
        CHECK(pitch_up > 0.15F);
        CHECK(pitch_dn < -0.15F);

        // Place cars on overpass, ramp, and underpass simultaneously and render cleanly.
        auto& tf0 = fix.reg.get<wope::components::TransformComponent>(fix.cars[0]);
        auto& ph0 = fix.reg.get<f1_racer::CarPhysicsComponent>(fix.cars[0]);
        tf0.position = {ov.pos.x, ov.pos.y, 0.0F};
        ph0.heading = std::atan2(ov.tangent.y, ov.tangent.x);
        ph0.layer = f1_racer::kTrackLayerOverpass;

        auto& tf1 = fix.reg.get<wope::components::TransformComponent>(fix.cars[1]);
        auto& ph1 = fix.reg.get<f1_racer::CarPhysicsComponent>(fix.cars[1]);
        tf1.position = {gr.pos.x, gr.pos.y, 0.0F};
        ph1.heading = std::atan2(gr.tangent.y, gr.tangent.x);
        ph1.layer = f1_racer::kTrackLayerGround;

        auto& tf2 = fix.reg.get<wope::components::TransformComponent>(fix.cars[2]);
        auto& ph2 = fix.reg.get<f1_racer::CarPhysicsComponent>(fix.cars[2]);
        tf2.position = {ru.pos.x, ru.pos.y, 0.0F};
        ph2.heading = h_up;
        ph2.layer = f1_racer::kTrackLayerOverpass;

        auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
        ren.set_camera_preset(f1_racer_3d::CameraViewPreset3D::DynamicChase, true);
        ren.update(0.0F, fix.reg, fix.track, st, fix.cars[0]);
        CHECK(ren.camera_rig().current_focus().y >= f1_racer_3d::kOverpassDeckY);

        ren.render(fix.reg, fix.track, st, fix.cars[0]);
        CHECK(ren.rasterizer().stats().triangles_rasterized > 500U);
        const auto& cbuf = ren.rasterizer().color_buffer();
        const wope::u8* px = cbuf.data();
        bool all_opaque = true;
        for (wope::usize p = 3U; p < cbuf.bytes().size(); p += 4U) {
            if (px[p] != 255U) {
                all_opaque = false;
                break;
            }
        }
        CHECK(all_opaque);
    }
}

void test_high_fps_interpolation_and_camera_phase_lock() {
    // 1. Car position + shortest-arc heading interpolation across -pi / +pi at alpha = 0.0 / 0.5 / 1.0.
    {
        HeadlessRaceFixture fix{};
        fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine,
                  f1_racer::RacePhase::Racing, false, 1U, 0U);
        f1_racer_3d::F1Racer3DRenderer ren{};
        ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
        ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);

        const entt::entity car = fix.cars[0];
        auto& tf = fix.reg.get<wope::components::TransformComponent>(car);
        auto& phys = fix.reg.get<f1_racer::CarPhysicsComponent>(car);
        auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);

        tf.position = {100.0F, 200.0F, 0.0F};
        phys.heading = wope::kPi - 0.10F;
        ren.capture_previous_state(fix.reg);

        tf.position = {120.0F, 240.0F, 0.0F};
        phys.heading = -wope::kPi + 0.10F;  // Shortest arc is +0.20 rad across the +/-pi seam.

        const auto p0 = ren.interpolated_car_pose(car, fix.reg, fix.track, 0.0F);
        const auto p5 = ren.interpolated_car_pose(car, fix.reg, fix.track, 0.5F);
        const auto p1 = ren.interpolated_car_pose(car, fix.reg, fix.track, 1.0F);

        CHECK(wope::distance(p0.pos, {100.0F, 200.0F}) < 1.0e-4F);
        CHECK(wope::distance(p5.pos, {110.0F, 220.0F}) < 1.0e-4F);
        CHECK(wope::distance(p1.pos, {120.0F, 240.0F}) < 1.0e-4F);

        CHECK(wope::wrapped_distance(p0.heading, wope::kPi - 0.10F, wope::kTwoPi) < 1.0e-4F);
        // Midpoint across +/-pi seam must be near +/-pi, NOT near 0!
        CHECK(wope::wrapped_distance(p5.heading, wope::kPi, wope::kTwoPi) < 1.0e-3F);
        CHECK(wope::wrapped_distance(p1.heading, -wope::kPi + 0.10F, wope::kTwoPi) < 1.0e-4F);

        // Render cleanly at alpha = 0.0 / 0.5 / 1.0.
        for (const wope::f32 a : {0.0F, 0.5F, 1.0F}) {
            ren.render(fix.reg, fix.track, st, car, a);
            CHECK(ren.rasterizer().stats().triangles_rasterized > 300U);
        }

        // 2. snap_all() discontinuity protection: zero streak after reset/track change.
        ren.snap_all();
        const auto snapped_0 = ren.interpolated_car_pose(car, fix.reg, fix.track, 0.0F);
        const auto snapped_5 = ren.interpolated_car_pose(car, fix.reg, fix.track, 0.5F);
        CHECK(wope::distance(snapped_0.pos, {120.0F, 240.0F}) < 1.0e-4F);
        CHECK(wope::distance(snapped_5.pos, {120.0F, 240.0F}) < 1.0e-4F);

        // 3. Large teleport (>20 world units = >160 sim units) automatically snaps with zero streak.
        ren.capture_previous_state(fix.reg);
        tf.position = {450.0F, 550.0F, 0.0F};
        const auto tele_0 = ren.interpolated_car_pose(car, fix.reg, fix.track, 0.0F);
        const auto tele_5 = ren.interpolated_car_pose(car, fix.reg, fix.track, 0.5F);
        CHECK(wope::distance(tele_0.pos, {450.0F, 550.0F}) < 1.0e-4F);
        CHECK(wope::distance(tele_5.pos, {450.0F, 550.0F}) < 1.0e-4F);
    }

    // 4. Phase-locked fixed-tick camera interpolation: zero beat-frequency error across 240Hz sub-frames.
    {
        HeadlessRaceFixture fix{};
        fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine,
                  f1_racer::RacePhase::Racing, false, 1U, f1_racer::kPlayerStartSlot);
        f1_racer_3d::F1Racer3DRenderer ren{};
        ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
        ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);

        const entt::entity player = fix.cars[f1_racer::kPlayerStartSlot];
        auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
        ren.snap_all();
        ren.update_visuals(0.0F, fix.reg, fix.track, st, player);

        wope::PlayerInputFrame gas{};
        gas.buttons = f1_racer::kInputBtnGas;
        constexpr wope::f32 kFixedDt = 1.0F / 60.0F;
        for (wope::u32 tick = 0U; tick < 45U; ++tick) {
            ren.capture_previous_state(fix.reg);
            fix.sim.advance_tick(tick, std::span<const wope::PlayerInputFrame>(&gas, 1U));
            ren.fixed_update(kFixedDt, fix.reg, fix.track, st, player);
            ren.update_visuals(kFixedDt, fix.reg, fix.track, st, player);
        }

        // Advance one more tick and inspect 240Hz sub-tick samples (alpha = 0, 0.25, 0.5, 0.75, 1.0).
        ren.capture_previous_state(fix.reg);
        fix.sim.advance_tick(45U, std::span<const wope::PlayerInputFrame>(&gas, 1U));
        ren.fixed_update(kFixedDt, fix.reg, fix.track, st, player);

        const auto cam0 = ren.camera_rig().build_camera(0.0F);
        const auto cam1 = ren.camera_rig().build_camera(1.0F);
        const auto car0 = ren.interpolated_car_pose(player, fix.reg, fix.track, 0.0F);
        const auto car1 = ren.interpolated_car_pose(player, fix.reg, fix.track, 1.0F);

        const wope::Vec3 car0_w = f1_racer_3d::sim_to_world_pos(car0.pos, car0.base_y);
        const wope::Vec3 car1_w = f1_racer_3d::sim_to_world_pos(car1.pos, car1.base_y);
        CHECK(wope::distance(car0.pos, car1.pos) > 0.5F);
        CHECK(wope::length(cam1.target - cam0.target) > 0.05F);

        const wope::Vec3 rel0 = car0_w - cam0.target;
        const wope::Vec3 rel1 = car1_w - cam1.target;
        for (const wope::f32 a : {0.25F, 0.50F, 0.75F}) {
            const auto cam_a = ren.camera_rig().build_camera(a);
            const auto car_a = ren.interpolated_car_pose(player, fix.reg, fix.track, a);
            const wope::Vec3 car_a_w = f1_racer_3d::sim_to_world_pos(car_a.pos, car_a.base_y);
            const wope::Vec3 rel_a = car_a_w - cam_a.target;
            const wope::Vec3 expected_rel = wope::lerp(rel0, rel1, a);
            CHECK(wope::length(rel_a - expected_rel) < 1.0e-3F);
        }

        // Pausing mid-race must keep camera focus anchored (no forward drift) while still allowing preset blends.
        st.phase = f1_racer::RacePhase::Paused;
        const wope::Vec3 paused_focus_start = ren.camera_rig().current_focus();
        for (int f = 0; f < 20; ++f) {
            ren.update_visuals(1.0F / 120.0F, fix.reg, fix.track, st, player);
        }
        const wope::Vec3 paused_focus_after = ren.camera_rig().current_focus();
        CHECK(wope::length(paused_focus_after - paused_focus_start) < 1.0e-4F);

        // Showcase menu camera still orbits smoothly during render-rate update_visuals without fixed_update.
        st.phase = f1_racer::RacePhase::CircuitSelect;
        ren.snap_all();
        ren.update_visuals(0.0F, fix.reg, fix.track, st, player);
        const wope::Vec3 showcase_eye_start = ren.camera_rig().build_camera(1.0F).eye;
        for (int f = 0; f < 30; ++f) {
            ren.update_visuals(1.0F / 120.0F, fix.reg, fix.track, st, player);
        }
        const wope::Vec3 showcase_eye_after = ren.camera_rig().build_camera(1.0F).eye;
        CHECK(wope::length(showcase_eye_after - showcase_eye_start) > 0.1F);
    }
}

void test_fps_invariant_fx_and_smooth_bridge_elevation() {
    // 1. FPS-invariant FX emission: 60Hz fixed ticks with 60FPS vs 240FPS visual updates emit identical counts.
    struct FxStats {
        wope::u64 emitted{0ULL};
        wope::usize active{0U};
        wope::usize skids{0U};
    };
    auto run_with_render_substeps = [](wope::u32 substeps_per_tick) -> FxStats {
        HeadlessRaceFixture fix{};
        fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Rain,
                  f1_racer::RacePhase::Racing, false, 1U, f1_racer::kPlayerStartSlot);
        f1_racer_3d::F1Racer3DRenderer ren{};
        ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
        ren.load_circuit(fix.track, f1_racer::WeatherType::Rain, true);

        const entt::entity player = fix.cars[f1_racer::kPlayerStartSlot];
        auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
        wope::PlayerInputFrame gas{};
        gas.buttons = f1_racer::kInputBtnGas | f1_racer::kInputBtnErs;
        constexpr wope::f32 kFixedDt = 1.0F / 60.0F;
        const wope::f32 vis_dt = kFixedDt / static_cast<wope::f32>(substeps_per_tick);

        for (wope::u32 tick = 0U; tick < 75U; ++tick) {
            ren.capture_previous_state(fix.reg);
            fix.sim.advance_tick(tick, std::span<const wope::PlayerInputFrame>(&gas, 1U));
            ren.fixed_update(kFixedDt, fix.reg, fix.track, st, player);
            for (wope::u32 s = 0U; s < substeps_per_tick; ++s) {
                ren.update_visuals(vis_dt, fix.reg, fix.track, st, player);
            }
        }
        return FxStats{
            .emitted = ren.total_particles_emitted(),
            .active = ren.active_particle_count(),
            .skids = ren.skid_count(),
        };
    };

    const FxStats fx_60 = run_with_render_substeps(1U);
    const FxStats fx_240 = run_with_render_substeps(4U);
    CHECK(fx_60.emitted > 0ULL);
    CHECK(fx_60.active > 0U);
    CHECK(fx_60.emitted == fx_240.emitted);
    CHECK(fx_60.skids == fx_240.skids);
    const wope::usize active_diff =
        (fx_60.active > fx_240.active) ? (fx_60.active - fx_240.active) : (fx_240.active - fx_60.active);
    // At most 1 tick's batch (<= kCarCount) may differ by 1 ULP on exact 12/60s (0.20s) particle expiry.
    CHECK(active_diff <= f1_racer::kCarCount);

    // 2. Smooth bridge elevation transition on Islands circuit (no abrupt 0.24F vertical pop).
    const auto islands = f1_racer::build_track(f1_racer::CircuitId::Islands);
    wope::f32 max_bridge_step = 0.0F;
    bool found_bridge_transition = false;
    const wope::f32 total_len = islands.total_length;
    wope::f32 prev_y = f1_racer_3d::world_deck_y(
        islands, islands.sample_at_distance(0.0F).pos, f1_racer::kTrackLayerGround);
    for (wope::f32 s = 1.0F; s < total_len; s += 1.0F) {
        const auto smp = islands.sample_at_distance(s);
        if (smp.layer != f1_racer::kTrackLayerGround || smp.elevation > 0.01F) {
            prev_y = f1_racer_3d::world_deck_y(islands, smp.pos, f1_racer::kTrackLayerGround);
            continue;
        }
        const wope::f32 y = f1_racer_3d::world_deck_y(islands, smp.pos, f1_racer::kTrackLayerGround);
        if (y > 0.02F && y < f1_racer_3d::kBridgeDeckY - 0.02F) {
            found_bridge_transition = true;
        }
        const wope::f32 step = std::abs(y - prev_y);
        if (step > max_bridge_step) {
            max_bridge_step = step;
        }
        prev_y = y;
    }
    CHECK(found_bridge_transition);
    CHECK(max_bridge_step < 0.06F);
}

void test_3d_speed_based_camera_zoom() {
    HeadlessRaceFixture fix{};
    fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine,
              f1_racer::RacePhase::Racing, false, 1U, f1_racer::kPlayerStartSlot);
    f1_racer_3d::F1Racer3DRenderer ren{};
    ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
    ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);

    auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
    const entt::entity local_car = fix.cars[f1_racer::kPlayerStartSlot];

    // Initial stationary snap starts slightly zoomed in (> 1.0x) with closer camera distance.
    ren.snap_all();
    ren.update(1.0F / 60.0F, fix.reg, fix.track, st, local_car);
    CHECK(std::abs(ren.zoom() - f1_racer::kSpeedZoomStartZoom) < 1.0e-4F);
    CHECK(ren.zoom() > 1.0F);
    const auto cam_start = ren.camera_rig().build_camera(1.0F);
    const wope::f32 start_dist = wope::length(cam_start.eye - cam_start.target);

    // Accelerating with gas + ERS zooms out smoothly and increases camera distance to show upcoming track.
    wope::PlayerInputFrame gas{};
    gas.buttons = f1_racer::kInputBtnGas | f1_racer::kInputBtnErs;
    for (wope::u32 tick = 0U; tick < 120U; ++tick) {
        ren.capture_previous_state(fix.reg);
        fix.sim.advance_tick(tick, std::span<const wope::PlayerInputFrame>(&gas, 1U));
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, local_car);
    }
    const wope::f32 fast_zoom = ren.zoom();
    const auto cam_fast = ren.camera_rig().build_camera(1.0F);
    const wope::f32 fast_dist = wope::length(cam_fast.eye - cam_fast.target);
    CHECK(fast_zoom < 0.92F);
    CHECK(fast_zoom >= f1_racer::kMinCameraZoom);
    CHECK(fast_dist > start_dist + 4.0F);

    // Pausing preserves the current speed-driven zoom instead of snapping or drifting.
    st.phase = f1_racer::RacePhase::Paused;
    ren.update(0.5F, fix.reg, fix.track, st, local_car);
    CHECK(std::abs(ren.zoom() - fast_zoom) < 1.0e-5F);
    st.phase = f1_racer::RacePhase::Racing;

    // Reloading a circuit resets zoom immediately to kSpeedZoomStartZoom without needing an update tick.
    ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, false);
    CHECK(std::abs(ren.zoom() - f1_racer::kSpeedZoomStartZoom) < 1.0e-4F);

    // Restore fast state, then coming to a stop zooms back in toward kSpeedZoomStartZoom.
    ren.set_zoom(fast_zoom);
    ren.update(1.0F / 60.0F, fix.reg, fix.track, st, local_car);
    const wope::f32 post_snap_fast_zoom = ren.zoom();
    CHECK(post_snap_fast_zoom < 0.92F);
    auto& p_phys = fix.reg.get<f1_racer::CarPhysicsComponent>(local_car);
    p_phys.velocity = {0.0F, 0.0F};
    p_phys.forward_speed = 0.0F;
    for (wope::u32 tick = 0U; tick < 90U; ++tick) {
        ren.capture_previous_state(fix.reg);
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, local_car);
    }
    CHECK(ren.zoom() > post_snap_fast_zoom + 0.15F);
    CHECK(ren.zoom() <= f1_racer::kSpeedZoomStartZoom + 1.0e-4F);
}

void test_articulated_car_animations_and_visual_diff() {
    HeadlessRaceFixture fix{};
    fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine,
              f1_racer::RacePhase::Racing, false, 1U, 0U);
    f1_racer_3d::F1Racer3DRenderer ren{};
    ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
    ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);
    ren.set_camera_preset(f1_racer_3d::CameraViewPreset3D::DynamicChase, true);

    auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
    const entt::entity car = fix.cars[0];
    auto& in = fix.reg.get<f1_racer::CarInputComponent>(car);
    auto& phys = fix.reg.get<f1_racer::CarPhysicsComponent>(car);

    auto check_all_opaque = [](const wope::PixelBuffer& buf) -> bool {
        const auto& bytes = buf.bytes();
        for (wope::usize i = 3U; i < bytes.size(); i += 4U) {
            if (bytes[i] != 255U) {
                return false;
            }
        }
        return true;
    };

    // 1. Baseline idle pose at fixed location.
    in = f1_racer::CarInputComponent{};
    phys.forward_speed = 0.0F;
    phys.lateral_speed = 0.0F;
    phys.ers_active = false;
    phys.slipstream_factor = 0.0F;
    ren.snap_all();
    ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);
    ren.render(fix.reg, fix.track, st, car);
    CHECK(check_all_opaque(ren.rasterizer().color_buffer()));
    const std::vector<wope::u8> idle_frame = ren.rasterizer().color_buffer().bytes();
    CHECK(ren.car_anim_state(0U).drs_spring.value < 0.05F);
    CHECK(ren.car_anim_state(0U).brake_heat < 0.05F);

    // 2. High-speed ERS + right steer (+0.85) + realistic negative lateral slip (-28.0) + kerb surface:
    //    DRS opens, pitch squats (+), roll & helmet lean OUTWARD left (-), helmet looks into corner (-), point light activates!
    in.throttle = 1.0F;
    in.brake = 0.0F;
    in.steer = 0.85F;
    in.ers = true;
    phys.forward_speed = 178.0F;
    phys.lateral_speed = 0.0F;
    phys.ers_active = true;
    phys.surface = f1_racer::SurfaceType::Kerb;
    for (int tick = 0; tick < 30; ++tick) {
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);
    }
    const wope::f32 steer_only_roll = ren.car_anim_state(0U).chassis.roll.value;
    CHECK(steer_only_roll < -0.05F);

    // Adding realistic negative lateral slip during a right turn reinforces outward roll (more negative, never cancels).
    phys.lateral_speed = -28.0F;
    for (int tick = 0; tick < 30; ++tick) {
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);
    }
    ren.render(fix.reg, fix.track, st, car);
    CHECK(check_all_opaque(ren.rasterizer().color_buffer()));
    const std::vector<wope::u8> ers_frame = ren.rasterizer().color_buffer().bytes();
    const auto ers_anim = ren.car_anim_state(0U);
    CHECK(ers_anim.drs_spring.value > 0.70F);
    CHECK(ers_anim.chassis.pitch.value > 0.03F);
    CHECK(ers_anim.chassis.roll.value < -0.08F);
    CHECK(ers_anim.chassis.roll.value < steer_only_roll - 0.015F);
    CHECK(ers_anim.helmet_yaw < -0.15F);
    CHECK(ers_anim.helmet_roll < -0.08F);
    CHECK(ren.rasterizer().point_light_count() > 0U);

    // Verify DRS flap angle sign: closed (-0.34 rad) pitches trailing edge (-X) UP above leading edge (+X);
    // open (~0.0 rad) flattens the flap horizontally.
    {
        const wope::f32 closed_ang = f1_racer_3d::F1Racer3DRenderer::drs_flap_angle_rad(0.0F);
        const wope::f32 open_ang = f1_racer_3d::F1Racer3DRenderer::drs_flap_angle_rad(1.0F);
        CHECK(closed_ang < -0.25F);
        CHECK(std::abs(open_ang) <= 0.08F);

        const auto& flap_verts = ren.assets().cars[0].rear_wing_flap.vertices;
        CHECK(!flap_verts.empty());
        wope::Vec3 trailing_pt = flap_verts.front().position;
        wope::Vec3 leading_pt = flap_verts.front().position;
        for (const auto& v : flap_verts) {
            if (v.position.x < trailing_pt.x) {
                trailing_pt = v.position;
            }
            if (v.position.x > leading_pt.x) {
                leading_pt = v.position;
            }
        }
        CHECK(trailing_pt.x < -0.10F);
        CHECK(leading_pt.x > 0.04F);

        const wope::Vec3 closed_trail =
            wope::transform_point(wope::mat4_rotation_z(closed_ang), trailing_pt);
        const wope::Vec3 closed_lead =
            wope::transform_point(wope::mat4_rotation_z(closed_ang), leading_pt);
        const wope::Vec3 open_trail =
            wope::transform_point(wope::mat4_rotation_z(open_ang), trailing_pt);
        const wope::Vec3 open_lead =
            wope::transform_point(wope::mat4_rotation_z(open_ang), leading_pt);
        // Closed high-downforce flap lifts trailing edge (-X) strictly higher than leading edge (+X).
        CHECK(closed_trail.y > closed_lead.y + 0.05F);
        // Open low-drag flap drops trailing edge back down level with leading edge.
        CHECK(open_trail.y < closed_trail.y - 0.04F);
        CHECK(std::abs(open_trail.y - open_lead.y) < 0.025F);
    }

    // 3. Heavy braking + left steer (-0.85) + realistic positive lateral slip (+24.0):
    //    DRS snaps closed, pitch dives (-), roll & helmet lean outward right (+), brake discs glow hot, rear light flares!
    in.throttle = 0.0F;
    in.brake = 1.0F;
    in.steer = -0.85F;
    in.ers = false;
    phys.ers_active = false;
    phys.forward_speed = 110.0F;
    phys.lateral_speed = 24.0F;
    phys.surface = f1_racer::SurfaceType::Asphalt;
    for (int tick = 0; tick < 30; ++tick) {
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);
    }
    ren.render(fix.reg, fix.track, st, car);
    CHECK(check_all_opaque(ren.rasterizer().color_buffer()));
    const std::vector<wope::u8> brake_frame = ren.rasterizer().color_buffer().bytes();
    const auto brake_anim = ren.car_anim_state(0U);
    CHECK(brake_anim.drs_spring.value < 0.20F);
    CHECK(brake_anim.chassis.pitch.value < -0.04F);
    CHECK(brake_anim.chassis.roll.value > 0.08F);
    CHECK(brake_anim.helmet_yaw > 0.15F);
    CHECK(brake_anim.helmet_roll > 0.08F);
    CHECK(brake_anim.brake_heat > 0.65F);
    CHECK(brake_anim.rear_light_glow >= 0.90F);
    CHECK(ren.rasterizer().point_light_count() > 0U);

    // Confirm rendered pixels visibly differ between idle, ERS+steer, and heavy braking states!
    wope::usize diff_idle_ers = 0U;
    wope::usize diff_ers_brake = 0U;
    for (wope::usize i = 0U; i < idle_frame.size(); i += 4U) {
        if (idle_frame[i] != ers_frame[i] || idle_frame[i + 1U] != ers_frame[i + 1U] ||
            idle_frame[i + 2U] != ers_frame[i + 2U]) {
            ++diff_idle_ers;
        }
        if (ers_frame[i] != brake_frame[i] || ers_frame[i + 1U] != brake_frame[i + 1U] ||
            ers_frame[i + 2U] != brake_frame[i + 2U]) {
            ++diff_ers_brake;
        }
    }
    CHECK(diff_idle_ers > 250U);
    CHECK(diff_ers_brake > 250U);

    // 4. Verify glowing brake discs are genuinely visible (NOT Z-occluded inside wheel cylinders):
    //    (a) Full-renderer comparison at identical car pose/speed (BroadcastTilt & DynamicChase) with hot vs cool brakes,
    //        detecting bright incandescent orange-gold brake rotor pixels (distinct from dark-blue livery & crimson rear LED).
    auto count_hot_brake_pixels = [](const std::vector<wope::u8>& a,
                                     const std::vector<wope::u8>& b) -> wope::usize {
        wope::usize count = 0U;
        for (wope::usize i = 0U; i < a.size(); i += 4U) {
            const wope::u8 r = a[i];
            const wope::u8 g = a[i + 1U];
            const wope::u8 bl = a[i + 2U];
            const bool is_hot_orange = (r >= 225U && g >= 85U && bl <= 75U);
            const bool changed = (r != b[i] || g != b[i + 1U] || bl != b[i + 2U]);
            if (is_hot_orange && changed) {
                ++count;
            }
        }
        return count;
    };
    in.steer = 0.0F;
    phys.lateral_speed = 0.0F;
    phys.forward_speed = 110.0F;
    for (const auto preset : {f1_racer_3d::CameraViewPreset3D::DynamicChase,
                              f1_racer_3d::CameraViewPreset3D::BroadcastTilt}) {
        ren.set_camera_preset(preset, true);
        in.brake = 1.0F;
        for (int tick = 0; tick < 30; ++tick) {
            ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);
        }
        CHECK(ren.car_anim_state(0U).brake_heat > 0.70F);
        ren.render(fix.reg, fix.track, st, car);
        const std::vector<wope::u8> hot_brake_frame = ren.rasterizer().color_buffer().bytes();

        in.brake = 0.0F;
        for (int tick = 0; tick < 90; ++tick) {
            ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);
        }
        CHECK(ren.car_anim_state(0U).brake_heat < 0.05F);
        ren.render(fix.reg, fix.track, st, car);
        const std::vector<wope::u8> cool_brake_frame = ren.rasterizer().color_buffer().bytes();

        const wope::usize visible_brake_px =
            count_hot_brake_pixels(hot_brake_frame, cool_brake_frame);
        CHECK(visible_brake_px >= 12U);
    }

    //    (b) Direct isolated wheel + brake_glow depth-test visibility check for BOTH front & rear wheels from both faces.
    {
        wope::Rasterizer3D r{};
        r.resize(160U, 120U);
        const auto& car_meshes = ren.assets().cars[0];
        const wope::Color clear_col{16U, 20U, 28U, 255U};
        const std::array<wope::Vec3, 2> eyes = {{
            {0.8F, 0.35F, 1.8F},   // +Z side
            {0.8F, 0.35F, -1.8F},  // -Z side
        }};
        for (const bool is_front : {true, false}) {
            const wope::Mesh3D& wheel_mesh =
                is_front ? car_meshes.wheel_front : car_meshes.wheel_rear;
            const wope::f32 face_off =
                f1_racer_3d::F1Racer3DRenderer::brake_glow_face_offset(is_front);
            for (const auto& eye : eyes) {
                wope::Camera3D cam{};
                cam.eye = eye;
                cam.target = {0.0F, 0.0F, 0.0F};
                cam.fov_y_rad = 45.0F * (wope::kPi / 180.0F);
                cam.near_z = 0.2F;
                cam.far_z = 20.0F;

                r.clear(clear_col);
                r.set_camera(cam);
                r.draw_mesh(wheel_mesh, wope::DrawParams3D{});
                const std::vector<wope::u8> wheel_only = r.color_buffer().bytes();

                r.clear(clear_col);
                r.set_camera(cam);
                r.draw_mesh(wheel_mesh, wope::DrawParams3D{});
                for (const wope::f32 side_sign : {-1.0F, 1.0F}) {
                    wope::DrawParams3D bp{};
                    const wope::Mat4 face_rot =
                        (side_sign < 0.0F) ? wope::mat4_rotation_y(wope::kPi) : wope::Mat4{};
                    bp.model = wope::mat4_translation({0.0F, 0.0F, side_sign * face_off}) *
                               face_rot * wope::mat4_scale({1.10F, 1.10F, 1.0F});
                    bp.emissive = 1.0F;
                    bp.double_sided = true;
                    bp.tint = {255U, 225U, 92U, 255U};
                    r.draw_mesh(car_meshes.brake_glow, bp);
                }
                const std::vector<wope::u8> wheel_with_glow = r.color_buffer().bytes();
                CHECK(count_hot_brake_pixels(wheel_with_glow, wheel_only) >= 120U);
            }
        }
    }
}

void test_high_fps_coasting_brake_heat_invariance() {
    HeadlessRaceFixture fix{};
    fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine,
              f1_racer::RacePhase::Racing, false, 1U, 0U);
    f1_racer_3d::F1Racer3DRenderer ren{};
    ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
    ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);

    auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
    const entt::entity car = fix.cars[0];
    auto& in = fix.reg.get<f1_racer::CarInputComponent>(car);
    auto& phys = fix.reg.get<f1_racer::CarPhysicsComponent>(car);

    // Prime car coasting cleanly at 160 units/s (no brake input).
    in = f1_racer::CarInputComponent{};
    phys.forward_speed = 160.0F;
    phys.lateral_speed = 0.0F;
    phys.ers_active = false;
    ren.snap_all();
    ren.fixed_update(1.0F / 60.0F, fix.reg, fix.track, st, car);
    ren.update_visuals(1.0F / 240.0F, fix.reg, fix.track, st, car);
    CHECK(ren.car_anim_state(0U).brake_heat < 1.0e-5F);

    // Simulate 30 fixed 60 Hz ticks of gentle coasting (-0.75 units/s per tick = 45 units/s^2 < 90 threshold)
    // interleaved with 4x 240 Hz render-rate update_visuals(1/240) calls per physics tick.
    // Previously dividing delta speed by 1/240 produced 180 > 90 and falsely spiked brake_heat!
    for (int tick = 0; tick < 30; ++tick) {
        phys.forward_speed -= 0.75F;
        ren.fixed_update(1.0F / 60.0F, fix.reg, fix.track, st, car);
        CHECK(ren.car_anim_state(0U).cached_decel > 40.0F);
        CHECK(ren.car_anim_state(0U).cached_decel < 50.0F);
        for (int sub = 0; sub < 4; ++sub) {
            ren.update_visuals(1.0F / 240.0F, fix.reg, fix.track, st, car);
            CHECK(ren.car_anim_state(0U).brake_heat < 1.0e-5F);
        }
    }

    // Conversely, genuine hard deceleration (-2.5 units/s per 60 Hz tick = 150 units/s^2 > 90 threshold)
    // still heats brake discs consistently even when rendered at 240 Hz!
    for (int tick = 0; tick < 15; ++tick) {
        phys.forward_speed -= 2.5F;
        ren.fixed_update(1.0F / 60.0F, fix.reg, fix.track, st, car);
        for (int sub = 0; sub < 4; ++sub) {
            ren.update_visuals(1.0F / 240.0F, fix.reg, fix.track, st, car);
        }
    }
    CHECK(ren.car_anim_state(0U).brake_heat > 0.25F);
}

void test_destructible_animations_smoke_and_vfx() {
    HeadlessRaceFixture fix{};
    fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine,
              f1_racer::RacePhase::Racing, false, 1U, 0U);
    f1_racer_3d::F1Racer3DRenderer ren{};
    ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
    ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);

    auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
    const entt::entity car = fix.cars[0];
    auto& tf = fix.reg.get<wope::components::TransformComponent>(car);
    auto& phys = fix.reg.get<f1_racer::CarPhysicsComponent>(car);

    // Locate one FuelDrum, one TireStack, and one Crate on Monza.
    wope::usize idx_drum = fix.track.destructibles.size();
    wope::usize idx_tire = fix.track.destructibles.size();
    wope::usize idx_crate = fix.track.destructibles.size();
    for (wope::usize i = 0U; i < fix.track.destructibles.size(); ++i) {
        const wope::u8 k = fix.track.destructibles[i].kind;
        if (k == f1_racer::kDestructibleFuelDrum && idx_drum == fix.track.destructibles.size()) {
            idx_drum = i;
        } else if (k == f1_racer::kDestructibleTireStack &&
                   idx_tire == fix.track.destructibles.size()) {
            idx_tire = i;
        } else if (k == f1_racer::kDestructibleCrate &&
                   idx_crate == fix.track.destructibles.size()) {
            idx_crate = i;
        }
    }
    CHECK(idx_drum < fix.track.destructibles.size());
    CHECK(idx_tire < fix.track.destructibles.size());
    CHECK(idx_crate < fix.track.destructibles.size());

    // Position player car near the FuelDrum with velocity so impact vector & blast light are in-view.
    const auto& drum = fix.track.destructibles[idx_drum];
    tf.position = {drum.pos.x, drum.pos.y, 0.0F};
    phys.velocity = {120.0F, 0.0F};
    phys.forward_speed = 120.0F;
    ren.snap_all();
    ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);

    // Break FuelDrum, TireStack, and Crate -> triggers DestructionAnimState + burst + shockwave + decals + spark streaks!
    st.destructibles_broken[idx_drum] = 1U;
    st.destructibles_broken[idx_tire] = 1U;
    st.destructibles_broken[idx_crate] = 1U;
    ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);

    CHECK(ren.active_destruction_count() >= 3U);
    CHECK(ren.active_particle_count() > 20U);
    CHECK(ren.active_shockwave_count() >= 3U);
    CHECK(ren.active_decal_count() >= 3U);
    CHECK(ren.active_spark_streak_count() >= 10U);
    CHECK(ren.active_light_count() > 0U);

    ren.render(fix.reg, fix.track, st, car);
    CHECK(ren.rasterizer().point_light_count() > 0U);

    // Verify strict a == 255 opaque invariant with active blast light, shockwaves, smoke, outline, vignette & flash!
    const auto& cbuf = ren.rasterizer().color_buffer();
    bool all_opaque = true;
    for (wope::usize i = 3U; i < cbuf.bytes().size(); i += 4U) {
        if (cbuf.bytes()[i] != 255U) {
            all_opaque = false;
            break;
        }
    }
    CHECK(all_opaque);

    // Advance 60 ticks (1s) and verify destruction animation progresses and emits lingering rising smoke plumes!
    const wope::u64 emitted_after_hit = ren.total_particles_emitted();
    for (int tick = 0; tick < 60; ++tick) {
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);
    }
    CHECK(ren.total_particles_emitted() > emitted_after_hit + 10ULL);
    CHECK(ren.destructible_anims()[idx_drum].anim.collapse_t >= 0.99F);
    CHECK(wope::length(ren.destructible_anims()[idx_drum].ballistic.rot) > 0.5F);

    // Verify Volcano and Islands animated landmarks render cleanly with dynamic lights & rising volcano smoke!
    for (const auto cid : {f1_racer::CircuitId::Volcano, f1_racer::CircuitId::Islands}) {
        HeadlessRaceFixture env_fix{};
        env_fix.setup(cid, f1_racer::WeatherType::Sunshine, f1_racer::RacePhase::Racing, false, 1U,
                      0U);
        ren.load_circuit(env_fix.track, f1_racer::WeatherType::Sunshine, true);
        auto& est = env_fix.reg.get<f1_racer::RaceStateComponent>(env_fix.state_e);
        for (int tick = 0; tick < 30; ++tick) {
            ren.update(1.0F / 60.0F, env_fix.reg, env_fix.track, est, env_fix.cars[0]);
        }
        ren.render(env_fix.reg, env_fix.track, est, env_fix.cars[0]);
        CHECK(ren.rasterizer().stats().triangles_rasterized > 300U);
        const auto& ebuf = ren.rasterizer().color_buffer();
        bool env_opaque = true;
        for (wope::usize i = 3U; i < ebuf.bytes().size(); i += 4U) {
            if (ebuf.bytes()[i] != 255U) {
                env_opaque = false;
                break;
            }
        }
        CHECK(env_opaque);
    }
}

void test_review_fix_regressions() {
    // 1. Tumbling broken destructible prop renders cleanly mid-collapse with strictly orthogonal
    //    local-space squash scale (zero shear from right-multiplying tumble rotations onto scale).
    {
        HeadlessRaceFixture fix{};
        fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine,
                  f1_racer::RacePhase::Racing, false, 1U, 0U);
        f1_racer_3d::F1Racer3DRenderer ren{};
        ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
        ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);

        auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
        const entt::entity car = fix.cars[0];
        auto& tf = fix.reg.get<wope::components::TransformComponent>(car);
        auto& phys = fix.reg.get<f1_racer::CarPhysicsComponent>(car);

        wope::usize idx_drum = fix.track.destructibles.size();
        for (wope::usize i = 0U; i < fix.track.destructibles.size(); ++i) {
            if (fix.track.destructibles[i].kind == f1_racer::kDestructibleFuelDrum) {
                idx_drum = i;
                break;
            }
        }
        CHECK(idx_drum < fix.track.destructibles.size());

        const auto& drum = fix.track.destructibles[idx_drum];
        tf.position = {drum.pos.x, drum.pos.y, 0.0F};
        phys.velocity = {135.0F, 0.0F};
        phys.forward_speed = 135.0F;
        ren.snap_all();
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);

        st.destructibles_broken[idx_drum] = 1U;
        for (int tick = 0; tick < 14; ++tick) {
            ren.update(1.0F / 60.0F, fix.reg, fix.track, st, car);
            if (tick == 4 || tick == 9 || tick == 13) {
                ren.render(fix.reg, fix.track, st, car);
                CHECK(ren.rasterizer().stats().triangles_rasterized > 300U);
                const auto& cbuf = ren.rasterizer().color_buffer();
                bool all_opaque = true;
                for (wope::usize p = 3U; p < cbuf.bytes().size(); p += 4U) {
                    if (cbuf.bytes()[p] != 255U) {
                        all_opaque = false;
                        break;
                    }
                }
                CHECK(all_opaque);
            }
        }

        // Verify live mid-collapse tumbling state has both squash (sy < 0.95) and significant tumble
        // rotation, and that keeping S(1, sy, 1) rightmost yields strictly orthogonal basis axes.
        const auto& inst = ren.destructible_anims()[idx_drum];
        CHECK(inst.anim.active);
        CHECK(inst.anim.collapse_t > 0.30F && inst.anim.collapse_t < 0.95F);
        CHECK(wope::length(inst.ballistic.rot) > 1.0F);
        const wope::f32 sy = std::max(0.20F, inst.anim.squash_y());
        CHECK(sy < 0.95F);
        const wope::Mat4 m =
            wope::mat4_translation(inst.origin + inst.ballistic.offset +
                                   wope::Vec3{0.0F, std::max(0.0F, inst.anim.offset_y()), 0.0F}) *
            wope::mat4_rotation_y(inst.anim.fall_yaw() + inst.ballistic.rot.y) *
            wope::mat4_rotation_x(inst.anim.tilt_angle() + inst.ballistic.rot.x * 0.45F) *
            wope::mat4_rotation_z(inst.ballistic.rot.z * 0.45F) *
            wope::mat4_scale({1.0F, sy, 1.0F});
        const wope::Vec3 col_x{m.elements[0], m.elements[1], m.elements[2]};
        const wope::Vec3 col_y{m.elements[4], m.elements[5], m.elements[6]};
        const wope::Vec3 col_z{m.elements[8], m.elements[9], m.elements[10]};
        CHECK(std::abs(wope::length(col_x) - 1.0F) < 1.0e-4F);
        CHECK(std::abs(wope::length(col_y) - sy) < 1.0e-4F);
        CHECK(std::abs(wope::length(col_z) - 1.0F) < 1.0e-4F);
        CHECK(std::abs(wope::dot(col_x, col_y)) < 1.0e-4F);
        CHECK(std::abs(wope::dot(col_y, col_z)) < 1.0e-4F);
        CHECK(std::abs(wope::dot(col_z, col_x)) < 1.0e-4F);
    }

    // 2. Single car wreck must not double-count point lights (0 duplicate transient lights in
    //    vfx_.lights, exactly 1 rasterizer point light for the destroyed car).
    {
        HeadlessRaceFixture fix{};
        fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine,
                  f1_racer::RacePhase::Racing, false, 1U, 0U);
        f1_racer_3d::F1Racer3DRenderer ren{};
        ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
        ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);

        auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
        const entt::entity player = fix.cars[0];
        ren.snap_all();
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, player);
        ren.render(fix.reg, fix.track, st, player);
        CHECK(ren.active_light_count() == 0U);
        CHECK(ren.rasterizer().point_light_count() == 0U);

        auto& p_phys = fix.reg.get<f1_racer::CarPhysicsComponent>(player);
        p_phys.destroyed = true;
        p_phys.explosion_timer = f1_racer::kExplosionDuration * 0.9F;
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, player);
        ren.render(fix.reg, fix.track, st, player);
        CHECK(ren.active_light_count() == 0U);
        CHECK(ren.rasterizer().point_light_count() == 1U);
    }

    // 3. Player car ERS/brake illumination is submitted before generic transient collision sparks
    //    so multi-car pileups (>= kMaxPointLights) cannot crowd out the player's own light.
    {
        HeadlessRaceFixture fix{};
        fix.setup(f1_racer::CircuitId::Monza, f1_racer::WeatherType::Sunshine,
                  f1_racer::RacePhase::Racing, false, 1U, 0U);
        f1_racer_3d::F1Racer3DRenderer ren{};
        ren.initialize(f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight);
        ren.load_circuit(fix.track, f1_racer::WeatherType::Sunshine, true);
        ren.set_camera_preset(f1_racer_3d::CameraViewPreset3D::DynamicChase, true);

        auto& st = fix.reg.get<f1_racer::RaceStateComponent>(fix.state_e);
        const entt::entity player = fix.cars[0];
        auto& p_tf = fix.reg.get<wope::components::TransformComponent>(player);
        auto& p_phys = fix.reg.get<f1_racer::CarPhysicsComponent>(player);
        p_phys.ers_active = false;
        p_phys.forward_speed = 0.0F;
        p_phys.velocity = {0.0F, 0.0F};

        // Place all 5 rivals 22 world units away (inside cull_radius, outside 6.2F light radius).
        for (wope::usize i = 1U; i < f1_racer::kCarCount; ++i) {
            auto& r_tf = fix.reg.get<wope::components::TransformComponent>(fix.cars[i]);
            r_tf.position = {p_tf.position.x + 176.0F, p_tf.position.y, 0.0F};
        }

        ren.snap_all();
        ren.update(1.0F / 60.0F, fix.reg, fix.track, st, player);
        p_phys.ers_active = true;
        ren.render(fix.reg, fix.track, st, player);
        CHECK(ren.active_light_count() == 0U);
        CHECK(ren.rasterizer().point_light_count() == 1U);
        const std::vector<wope::u8> clean_ers_frame = ren.rasterizer().color_buffer().bytes();

        // Emit >= kMaxPointLights transient collision spark lights from the distant rival pileup
        // via fixed_update while player ERS is toggled off (no player particles or clock advance).
        p_phys.ers_active = false;
        for (int wave = 0; wave < 2; ++wave) {
            for (wope::usize i = 1U; i < f1_racer::kCarCount; ++i) {
                auto& r_phys = fix.reg.get<f1_racer::CarPhysicsComponent>(fix.cars[i]);
                r_phys.health -= 10.0F;
                r_phys.hit_cooldown = 0.40F + static_cast<wope::f32>(wave) * 0.20F;
            }
            ren.fixed_update(1.0F / 60.0F, fix.reg, fix.track, st, player);
        }
        CHECK(ren.active_light_count() >= wope::Rasterizer3D::kMaxPointLights);

        p_phys.ers_active = true;
        ren.render(fix.reg, fix.track, st, player);
        CHECK(ren.rasterizer().point_light_count() == wope::Rasterizer3D::kMaxPointLights);
        const std::vector<wope::u8> pileup_ers_frame = ren.rasterizer().color_buffer().bytes();

        // Also capture the same scene with player ERS turned off to verify the cyan ERS light
        // visibly illuminates the local patch around the player car.
        p_phys.ers_active = false;
        ren.render(fix.reg, fix.track, st, player);
        const std::vector<wope::u8> no_ers_frame = ren.rasterizer().color_buffer().bytes();

        const auto cam = ren.camera_rig().build_camera(1.0F);
        const wope::f32 py =
            f1_racer_3d::world_deck_y(fix.track, {p_tf.position.x, p_tf.position.y}, p_phys.layer);
        const wope::Vec3 pw = f1_racer_3d::sim_to_world_pos({p_tf.position.x, p_tf.position.y}, py);
        wope::Vec2 screen_pt{};
        CHECK(cam.project_to_screen(pw, f1_racer_3d::kViewportWidth, f1_racer_3d::kViewportHeight,
                                    screen_pt));

        const wope::i32 cx = static_cast<wope::i32>(screen_pt.x);
        const wope::i32 cy = static_cast<wope::i32>(screen_pt.y);
        const wope::i32 x0 = std::max<wope::i32>(0, cx - 24);
        const wope::i32 x1 =
            std::min<wope::i32>(static_cast<wope::i32>(f1_racer_3d::kViewportWidth) - 1, cx + 24);
        const wope::i32 y0 = std::max<wope::i32>(0, cy - 24);
        const wope::i32 y1 =
            std::min<wope::i32>(static_cast<wope::i32>(f1_racer_3d::kViewportHeight) - 1, cy + 24);

        wope::usize diff_clean_vs_pileup = 0U;
        wope::usize diff_pileup_vs_no_ers = 0U;
        for (wope::i32 y = y0; y <= y1; ++y) {
            for (wope::i32 x = x0; x <= x1; ++x) {
                const wope::usize idx =
                    (static_cast<wope::usize>(y) * f1_racer_3d::kViewportWidth +
                     static_cast<wope::usize>(x)) *
                    4U;
                if (clean_ers_frame[idx] != pileup_ers_frame[idx] ||
                    clean_ers_frame[idx + 1U] != pileup_ers_frame[idx + 1U] ||
                    clean_ers_frame[idx + 2U] != pileup_ers_frame[idx + 2U]) {
                    ++diff_clean_vs_pileup;
                }
                if (pileup_ers_frame[idx] != no_ers_frame[idx] ||
                    pileup_ers_frame[idx + 1U] != no_ers_frame[idx + 1U] ||
                    pileup_ers_frame[idx + 2U] != no_ers_frame[idx + 2U]) {
                    ++diff_pileup_vs_no_ers;
                }
            }
        }
        CHECK(diff_clean_vs_pileup == 0U);
        CHECK(diff_pileup_vs_no_ers > 80U);
    }
}

}  // namespace

int main() {
    test_asset_library_and_all_12_circuits();
    test_3d_rendering_perspective_and_cameras();
    test_3d_fx_and_rollback_determinism();
    test_pause_freeze_lightning_and_ai_takeover();
    test_3d_overpass_bridges_and_ramps();
    test_high_fps_interpolation_and_camera_phase_lock();
    test_fps_invariant_fx_and_smooth_bridge_elevation();
    test_3d_speed_based_camera_zoom();
    test_articulated_car_animations_and_visual_diff();
    test_high_fps_coasting_brake_heat_invariance();
    test_destructible_animations_smoke_and_vfx();
    test_review_fix_regressions();

    if (g_failures > 0) {
        std::fprintf(stderr, "wope_f1_racer_3d_test FAILED (%d failures)\n", g_failures);
        return EXIT_FAILURE;
    }
    std::printf(
        "wope_f1_racer_3d_test PASSED (all 12 3D circuits, 7 destructible kinds, articulated F1 animations, visible brake glow, 240 Hz decel invariance, destruction smoke/VFX, dynamic lights, post-FX, 3D overpasses/ramps, high-FPS interpolation, camera phase-lock, speed zoom, pause, AI takeover & rollback verified)\n");
    return EXIT_SUCCESS;
}
