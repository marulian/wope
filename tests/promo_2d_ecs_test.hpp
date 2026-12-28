#pragma once

/**
 * @file promo_2d_ecs_test.hpp
 * @brief Self-contained unit tests for promoted 2D VFX, Screen-FX drivers, math helpers,
 *        rollback tracking, and deterministic ECS/AI utilities.
 */

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <span>
#include <vector>

#include "wope/wope.hpp"

namespace wope::promo_2d_ecs_test_detail {

inline void require(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "[promo_2d_ecs_test] FAILED at line %d: %s\n", line, expr);
        std::abort();
    }
}

inline bool approx_eq(f32 a, f32 b, f32 eps = 1.0e-4F) noexcept {
    return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= eps;
}

struct SortTagA {
    u32 sim_id{0U};
};

struct SortTagB {
    u32 team{0U};
};

struct SingletonState {
    u32 score{0U};
};

struct AbsentSingleton {
    u32 unused{0U};
};

struct CustomTimedFx {
    f32 life{1.0F};
    f32 max_life{1.0F};
    u32 id{0U};
    f32 accum{0.0F};
};

}  // namespace wope::promo_2d_ecs_test_detail

#define WOPE_PROMO2D_CHECK(expr) \
    ::wope::promo_2d_ecs_test_detail::require(static_cast<bool>(expr), #expr, __LINE__)

inline void run_promo_2d_ecs_tests() {
    using namespace wope;
    using namespace wope::promo_2d_ecs_test_detail;

    // -------------------------------------------------------------------------
    // 1. Math helpers: normalized_or (Vec2/Vec3) & move_toward_angle
    // -------------------------------------------------------------------------
    {
        const Vec2 n2 = normalized_or(Vec2{3.0F, 4.0F});
        WOPE_PROMO2D_CHECK(approx_eq(n2.x, 0.6F) && approx_eq(n2.y, 0.8F));

        const Vec2 z2 = normalized_or(Vec2{0.0F, 0.0F});
        WOPE_PROMO2D_CHECK(z2.x == 1.0F && z2.y == 0.0F);

        const Vec2 fb2 = normalized_or(Vec2{1.0e-6F, -1.0e-6F}, Vec2{0.0F, -1.0F});
        WOPE_PROMO2D_CHECK(fb2.x == 0.0F && fb2.y == -1.0F);

        const f32 nan_f = std::numeric_limits<f32>::quiet_NaN();
        const f32 inf_f = std::numeric_limits<f32>::infinity();
        const Vec2 nan2 = normalized_or(Vec2{nan_f, 1.0F}, Vec2{0.0F, 1.0F});
        WOPE_PROMO2D_CHECK(nan2.x == 0.0F && nan2.y == 1.0F);
        const Vec2 inf2 = normalized_or(Vec2{inf_f, 0.0F}, Vec2{-1.0F, 0.0F});
        WOPE_PROMO2D_CHECK(inf2.x == -1.0F && inf2.y == 0.0F);

        const Vec3 n3 = normalized_or(Vec3{0.0F, 3.0F, 4.0F});
        WOPE_PROMO2D_CHECK(approx_eq(n3.x, 0.0F) && approx_eq(n3.y, 0.6F) &&
                           approx_eq(n3.z, 0.8F));

        const Vec3 z3 = normalized_or(Vec3{0.0F, 0.0F, 0.0F});
        WOPE_PROMO2D_CHECK(z3.x == 0.0F && z3.y == 0.0F && z3.z == -1.0F);

        const Vec3 nan3 = normalized_or(Vec3{1.0F, nan_f, 0.0F}, Vec3{0.0F, 1.0F, 0.0F});
        WOPE_PROMO2D_CHECK(nan3.x == 0.0F && nan3.y == 1.0F && nan3.z == 0.0F);

        // move_toward_angle: basic step, exact arrival, shortest-arc wrap across +-pi
        WOPE_PROMO2D_CHECK(approx_eq(move_toward_angle(0.0F, 1.0F, 0.25F), 0.25F));
        WOPE_PROMO2D_CHECK(approx_eq(move_toward_angle(0.0F, 0.2F, 0.5F), 0.2F));
        WOPE_PROMO2D_CHECK(approx_eq(move_toward_angle(0.5F, 1.5F, 0.0F), 0.5F));
        WOPE_PROMO2D_CHECK(approx_eq(move_toward_angle(0.5F, 1.5F, -1.0F), 0.5F));

        // Wrap across +pi -> -pi (3.0 -> -3.0 is +0.283185 rad, NOT -6.0 rad)
        const f32 step_wrap_pos = move_toward_angle(3.0F, -3.0F, 0.2F);
        WOPE_PROMO2D_CHECK(step_wrap_pos < -3.0F || step_wrap_pos > 3.0F);
        WOPE_PROMO2D_CHECK(
            approx_eq(wrapped_distance(step_wrap_pos, -3.0F, kTwoPi),
                      wrapped_distance(3.0F, -3.0F, kTwoPi) - 0.2F, 1.0e-3F));

        // Wrap across -pi -> +pi (-3.0 -> +3.0 is -0.283185 rad)
        const f32 step_wrap_neg = move_toward_angle(-3.0F, 3.0F, 0.2F);
        WOPE_PROMO2D_CHECK(
            approx_eq(wrapped_distance(step_wrap_neg, 3.0F, kTwoPi),
                      wrapped_distance(-3.0F, 3.0F, kTwoPi) - 0.2F, 1.0e-3F));

        // Large finite angle & non-finite guards
        const f32 huge_res = move_toward_angle(1000.0F * kTwoPi, 0.5F, 0.25F);
        WOPE_PROMO2D_CHECK(std::isfinite(huge_res) && approx_eq(huge_res, 0.25F, 2.0e-2F));
        WOPE_PROMO2D_CHECK(move_toward_angle(nan_f, 1.0F, 0.5F) == 0.0F);
        WOPE_PROMO2D_CHECK(approx_eq(move_toward_angle(0.75F, nan_f, 0.5F), 0.75F));
        WOPE_PROMO2D_CHECK(approx_eq(move_toward_angle(0.75F, 1.5F, inf_f), 0.75F));
    }

    // -------------------------------------------------------------------------
    // 2. Core RNG: mix_seed_u32
    // -------------------------------------------------------------------------
    {
        constexpr u32 s0 = mix_seed_u32(0ULL);
        constexpr u32 s1 = mix_seed_u32(1ULL);
        constexpr u32 smax = mix_seed_u32(0xFFFFFFFFFFFFFFFFULL);
        WOPE_PROMO2D_CHECK(s0 != 0U && s1 != 0U && smax != 0U);
        WOPE_PROMO2D_CHECK(s0 != s1 && s1 != smax && s0 != smax);
        WOPE_PROMO2D_CHECK(mix_seed_u32(0x123456789ABCDEF0ULL) ==
                           mix_seed_u32(0x123456789ABCDEF0ULL));
        for (u64 i = 0ULL; i < 1024ULL; ++i) {
            WOPE_PROMO2D_CHECK(mix_seed_u32(i * 0x9E3779B97F4A7C15ULL) != 0U);
        }
    }

    // -------------------------------------------------------------------------
    // 3. Net simulation: ResimTracker
    // -------------------------------------------------------------------------
    {
        net::ResimTracker tracker{};
        WOPE_PROMO2D_CHECK(tracker.highest_tick == 0U);
        WOPE_PROMO2D_CHECK(!tracker.begin_tick(net::TickContext{.tick = 0U, .is_resimulating = false}));
        WOPE_PROMO2D_CHECK(tracker.highest_tick == 1U);
        WOPE_PROMO2D_CHECK(!tracker.begin_tick(net::TickContext{.tick = 1U, .is_resimulating = false}));
        WOPE_PROMO2D_CHECK(tracker.highest_tick == 2U);

        // Already-simulated tick -> resim = true, highest_tick unchanged
        WOPE_PROMO2D_CHECK(tracker.begin_tick(net::TickContext{.tick = 1U, .is_resimulating = false}));
        WOPE_PROMO2D_CHECK(tracker.highest_tick == 2U);

        // Explicit is_resimulating on future tick -> resim = true, highest_tick unchanged
        WOPE_PROMO2D_CHECK(tracker.begin_tick(net::TickContext{.tick = 5U, .is_resimulating = true}));
        WOPE_PROMO2D_CHECK(tracker.highest_tick == 2U);

        // Fresh forward tick after rollback -> resim = false, advances
        WOPE_PROMO2D_CHECK(!tracker.begin_tick(net::TickContext{.tick = 2U, .is_resimulating = false}));
        WOPE_PROMO2D_CHECK(tracker.highest_tick == 3U);

        tracker.reset();
        WOPE_PROMO2D_CHECK(tracker.highest_tick == 0U);
        WOPE_PROMO2D_CHECK(!tracker.begin_tick(net::TickContext{.tick = 0U, .is_resimulating = false}));
    }

    // -------------------------------------------------------------------------
    // 4. Spatial query: CircleOverlap2D, test_circle_overlap_2d, separate_circle_pair_2d
    // -------------------------------------------------------------------------
    {
        const auto miss = spatial::test_circle_overlap_2d({0.0F, 0.0F}, 4.0F, {10.0F, 0.0F}, 4.0F);
        WOPE_PROMO2D_CHECK(!miss.overlapping);

        const auto touch = spatial::test_circle_overlap_2d({0.0F, 0.0F}, 4.0F, {8.0F, 0.0F}, 4.0F);
        WOPE_PROMO2D_CHECK(!touch.overlapping);

        const auto hit = spatial::test_circle_overlap_2d({0.0F, 0.0F}, 5.0F, {6.0F, 0.0F}, 5.0F);
        WOPE_PROMO2D_CHECK(hit.overlapping);
        WOPE_PROMO2D_CHECK(approx_eq(hit.normal.x, 1.0F) && approx_eq(hit.normal.y, 0.0F));
        WOPE_PROMO2D_CHECK(approx_eq(hit.penetration, 4.0F));

        // Coincident centers resolve along fallback (1, 0)
        const auto coin = spatial::test_circle_overlap_2d({3.0F, 3.0F}, 2.0F, {3.0F, 3.0F}, 3.0F);
        WOPE_PROMO2D_CHECK(coin.overlapping && approx_eq(coin.normal.x, 1.0F) &&
                           approx_eq(coin.penetration, 5.0F));

        // Full separation (stiffness = 1.0)
        Vec2 a{0.0F, 0.0F};
        Vec2 b{6.0F, 0.0F};
        WOPE_PROMO2D_CHECK(spatial::separate_circle_pair_2d(a, 5.0F, b, 5.0F, 1.0F));
        WOPE_PROMO2D_CHECK(approx_eq(a.x, -2.0F) && approx_eq(b.x, 8.0F));
        WOPE_PROMO2D_CHECK(approx_eq(distance(a, b), 10.0F));

        // Half-locked separation (lock_a = true -> only b moves)
        a = {0.0F, 0.0F};
        b = {6.0F, 0.0F};
        WOPE_PROMO2D_CHECK(spatial::separate_circle_pair_2d(a, 5.0F, b, 5.0F, 1.0F, true, false));
        WOPE_PROMO2D_CHECK(approx_eq(a.x, 0.0F) && approx_eq(b.x, 10.0F));

        // Half-locked separation (lock_b = true -> only a moves)
        a = {0.0F, 0.0F};
        b = {6.0F, 0.0F};
        WOPE_PROMO2D_CHECK(spatial::separate_circle_pair_2d(a, 5.0F, b, 5.0F, 0.5F, false, true));
        WOPE_PROMO2D_CHECK(approx_eq(a.x, -2.0F) && approx_eq(b.x, 6.0F));

        // Both locked -> returns false, no movement
        a = {0.0F, 0.0F};
        b = {2.0F, 0.0F};
        WOPE_PROMO2D_CHECK(!spatial::separate_circle_pair_2d(a, 5.0F, b, 5.0F, 1.0F, true, true));
        WOPE_PROMO2D_CHECK(approx_eq(a.x, 0.0F) && approx_eq(b.x, 2.0F));
    }

    // -------------------------------------------------------------------------
    // 5. ECS registry_utils: collect_sorted_entities, destroy_all_with, find_singleton
    // -------------------------------------------------------------------------
    {
        entt::registry reg{};
        const entt::entity e1 = reg.create();
        const entt::entity e2 = reg.create();
        const entt::entity e3 = reg.create();
        const entt::entity e4 = reg.create();
        reg.emplace<SortTagA>(e1, SortTagA{30U});
        reg.emplace<SortTagA>(e2, SortTagA{10U});
        reg.emplace<SortTagA>(e3, SortTagA{20U});
        reg.emplace<SortTagA>(e4, SortTagA{20U});  // Tie-break on entity ID
        reg.emplace<SortTagB>(e1, SortTagB{1U});
        reg.emplace<SortTagB>(e3, SortTagB{2U});

        // Vector scratch overload with (entity) lambda
        std::vector<ecs::SortedEntity<u32>> scratch{};
        scratch.reserve(16U);
        const auto* cap_before = scratch.data();
        ecs::collect_sorted_entities<SortTagA>(
            reg, scratch, [&](entt::entity e) { return reg.get<SortTagA>(e).sim_id; });
        WOPE_PROMO2D_CHECK(scratch.size() == 4U);
        WOPE_PROMO2D_CHECK(scratch.data() == cap_before);  // Zero reallocation
        WOPE_PROMO2D_CHECK(scratch[0].key == 10U && scratch[0].entity == e2);
        WOPE_PROMO2D_CHECK(scratch[1].key == 20U && scratch[2].key == 20U);
        WOPE_PROMO2D_CHECK(entt::to_integral(scratch[1].entity) <
                           entt::to_integral(scratch[2].entity));
        WOPE_PROMO2D_CHECK(scratch[3].key == 30U && scratch[3].entity == e1);

        // Multi-component overload with (entity, const Comps&...) lambda
        ecs::collect_sorted_entities<SortTagA, SortTagB>(
            reg, scratch,
            [](entt::entity, const SortTagA& a, const SortTagB&) { return a.sim_id; });
        WOPE_PROMO2D_CHECK(scratch.size() == 2U);
        WOPE_PROMO2D_CHECK(scratch[0].entity == e3 && scratch[1].entity == e1);

        // Fixed-buffer std::span overload (zero heap allocs) — deterministic smallest-K even on overflow!
        std::array<ecs::SortedEntity<u32>, 3> fixed_buf{};
        const usize written = ecs::collect_sorted_entities<SortTagA>(
            reg, std::span<ecs::SortedEntity<u32>>{fixed_buf},
            [](entt::entity, const SortTagA& a) { return a.sim_id; });
        WOPE_PROMO2D_CHECK(written == 3U);
        WOPE_PROMO2D_CHECK(fixed_buf[0].key == 10U && fixed_buf[0].entity == e2);
        WOPE_PROMO2D_CHECK(fixed_buf[1].key == 20U && fixed_buf[2].key == 20U);
        WOPE_PROMO2D_CHECK(entt::to_integral(fixed_buf[1].entity) <
                           entt::to_integral(fixed_buf[2].entity));

        // Floating-point keys with NaN must obey strict weak ordering (finite before NaN, no UB).
        {
            entt::registry f_reg{};
            const entt::entity fc = f_reg.create();  // lowest ID, key 20
            const entt::entity fa = f_reg.create();  // middle ID, key NaN
            const entt::entity fb = f_reg.create();  // highest ID, key 10
            const entt::entity fd = f_reg.create();  // second NaN to check tie-break
            f_reg.emplace<SortTagA>(fc, SortTagA{2U});
            f_reg.emplace<SortTagA>(fa, SortTagA{0U});
            f_reg.emplace<SortTagA>(fb, SortTagA{1U});
            f_reg.emplace<SortTagA>(fd, SortTagA{3U});
            const f32 kNanKey = std::numeric_limits<f32>::quiet_NaN();
            const auto key_fn = [&](entt::entity, const SortTagA& t) -> f32 {
                if (t.sim_id == 1U) {
                    return 10.0F;
                }
                if (t.sim_id == 2U) {
                    return 20.0F;
                }
                return kNanKey;
            };
            std::vector<ecs::SortedEntity<f32>> f_vec{};
            ecs::collect_sorted_entities<SortTagA>(f_reg, f_vec, key_fn);
            WOPE_PROMO2D_CHECK(f_vec.size() == 4U);
            WOPE_PROMO2D_CHECK(f_vec[0].entity == fb && approx_eq(f_vec[0].key, 10.0F));
            WOPE_PROMO2D_CHECK(f_vec[1].entity == fc && approx_eq(f_vec[1].key, 20.0F));
            WOPE_PROMO2D_CHECK(std::isnan(f_vec[2].key) && std::isnan(f_vec[3].key));
            WOPE_PROMO2D_CHECK(entt::to_integral(f_vec[2].entity) <
                               entt::to_integral(f_vec[3].entity));

            std::array<ecs::SortedEntity<f32>, 2> f_span{};
            const usize f_written = ecs::collect_sorted_entities<SortTagA>(
                f_reg, std::span<ecs::SortedEntity<f32>>{f_span}, key_fn);
            WOPE_PROMO2D_CHECK(f_written == 2U);
            WOPE_PROMO2D_CHECK(f_span[0].entity == fb && f_span[1].entity == fc);
        }

        // Singleton lookup (absent -> present -> mutable & const)
        WOPE_PROMO2D_CHECK(ecs::find_singleton<SingletonState>(reg) == nullptr);
        WOPE_PROMO2D_CHECK(ecs::find_singleton_entity<SingletonState>(reg) == entt::null);
        const entt::entity se = reg.create();
        reg.emplace<SingletonState>(se, SingletonState{42U});
        WOPE_PROMO2D_CHECK(ecs::find_singleton_entity<SingletonState>(reg) == se);
        SingletonState* s_mut = ecs::find_singleton<SingletonState>(reg);
        WOPE_PROMO2D_CHECK(s_mut != nullptr && s_mut->score == 42U);
        s_mut->score = 99U;
        const entt::registry& creg = reg;
        const SingletonState* s_const = ecs::find_singleton<SingletonState>(creg);
        WOPE_PROMO2D_CHECK(s_const != nullptr && s_const->score == 99U);
        WOPE_PROMO2D_CHECK(ecs::find_singleton<AbsentSingleton>(creg) == nullptr);

        // destroy_all_with (selective multi-component, then single-component with scratch)
        std::vector<entt::entity> destroy_scratch{};
        ecs::destroy_all_with<SortTagA, SortTagB>(reg, &destroy_scratch);
        WOPE_PROMO2D_CHECK(!reg.valid(e1) && !reg.valid(e3));
        WOPE_PROMO2D_CHECK(reg.valid(e2) && reg.valid(e4) && reg.valid(se));
        ecs::destroy_all_with<SortTagA>(reg);
        WOPE_PROMO2D_CHECK(!reg.valid(e2) && !reg.valid(e4) && reg.valid(se));
    }

    // -------------------------------------------------------------------------
    // 6. AI steering2d: corner navigation + corner-commit + stuck bias flip
    // -------------------------------------------------------------------------
    {
        // Corner obstacle box: x in [20, 40], y in [-12, 12]; actor goes from (0, 0) to (60, 0)
        auto box_blocked = [](Vec2 p) noexcept {
            return (p.x >= 20.0F && p.x <= 40.0F && p.y >= -12.0F && p.y <= 12.0F);
        };
        ai::ObstacleSteerState st{};
        st.last_progress_pos = {0.0F, 0.0F};
        const ai::ObstacleSteerConfig cfg{};
        Vec2 pos{0.0F, 0.0F};
        const Vec2 target{60.0F, 0.0F};
        constexpr f32 kDt = 1.0F / 60.0F;
        constexpr f32 kStep = 1.2F;
        bool reached = false;
        bool saw_commit = false;
        for (u32 tick = 0U; tick < 300U; ++tick) {
            const auto res = ai::step_obstacle_steer(st, pos, target, kStep, kDt, cfg, box_blocked);
            WOPE_PROMO2D_CHECK(!box_blocked(res.next_pos));
            pos = res.next_pos;
            if (st.commit_timer > 0.0F) {
                saw_commit = true;
            }
            if (distance(pos, target) <= 1.5F) {
                reached = true;
                break;
            }
        }
        WOPE_PROMO2D_CHECK(saw_commit);
        WOPE_PROMO2D_CHECK(reached);

        // Anti-stuck progress watchdog & completely boxed-in bias flip (must NOT double-flip!)
        ai::ObstacleSteerState trapped{};
        trapped.bias = 1;
        trapped.stuck_timer = 0.40F;  // Triggers watchdog on the exact same blocked tick
        trapped.last_progress_pos = {10.0F, 10.0F};
        const auto all_blocked = [](Vec2) noexcept { return true; };
        const auto trapped_res = ai::step_obstacle_steer(trapped, {10.0F, 10.0F}, {50.0F, 10.0F},
                                                         1.0F, 0.1F, cfg, all_blocked);
        WOPE_PROMO2D_CHECK(!trapped_res.moved);
        WOPE_PROMO2D_CHECK(trapped_res.flipped_bias);
        WOPE_PROMO2D_CHECK(trapped.bias == -1);  // Single flip, not double-flipped back to +1
        WOPE_PROMO2D_CHECK(trapped.commit_timer >= cfg.stuck_commit_duration - 1.0e-4F);

        // Progress watchdog flips bias when moving back-and-forth with net progress < min_progress_sq
        ai::ObstacleSteerState stuck_st{};
        stuck_st.bias = 1;
        stuck_st.last_progress_pos = {0.0F, 0.0F};
        ai::ObstacleSteerConfig fast_cfg{};
        fast_cfg.stuck_interval = 0.20F;
        fast_cfg.min_progress_sq = 100.0F;
        const auto never_blocked = [](Vec2) noexcept { return false; };
        const auto w1 = ai::step_obstacle_steer(stuck_st, {0.0F, 0.0F}, {50.0F, 0.0F}, 0.5F, 0.25F,
                                                fast_cfg, never_blocked);
        WOPE_PROMO2D_CHECK(w1.moved);
        WOPE_PROMO2D_CHECK(w1.flipped_bias);
        WOPE_PROMO2D_CHECK(stuck_st.bias == -1);

        // dt <= 0 and step_dist <= 0 must return early with zero motion and zero state mutation.
        ai::ObstacleSteerState paused_st{};
        paused_st.bias = 1;
        paused_st.commit_timer = 0.30F;
        paused_st.stuck_timer = 0.20F;
        paused_st.last_progress_pos = {5.0F, 5.0F};
        const auto z_dt = ai::step_obstacle_steer(paused_st, {10.0F, 10.0F}, {50.0F, 10.0F}, 1.0F,
                                                  0.0F, cfg, all_blocked);
        WOPE_PROMO2D_CHECK(!z_dt.moved && !z_dt.flipped_bias &&
                           approx_eq(z_dt.next_pos.x, 10.0F) && paused_st.bias == 1 &&
                           approx_eq(paused_st.commit_timer, 0.30F) &&
                           approx_eq(paused_st.stuck_timer, 0.20F));
        const auto neg_dt = ai::step_obstacle_steer(paused_st, {10.0F, 10.0F}, {50.0F, 10.0F}, 1.0F,
                                                    -0.05F, cfg, never_blocked);
        WOPE_PROMO2D_CHECK(!neg_dt.moved && paused_st.bias == 1 &&
                           approx_eq(paused_st.commit_timer, 0.30F));

        // Poisoned NaN state self-heals on next valid step; NaN pos returns finite {0,0}.
        const f32 kNan = std::numeric_limits<f32>::quiet_NaN();
        ai::ObstacleSteerState nan_st{};
        nan_st.commit_timer = kNan;
        nan_st.stuck_timer = kNan;
        nan_st.last_progress_pos = {kNan, kNan};
        const auto heal_res = ai::step_obstacle_steer(nan_st, {0.0F, 0.0F}, {20.0F, 0.0F}, 1.0F,
                                                      0.1F, cfg, never_blocked);
        WOPE_PROMO2D_CHECK(heal_res.moved && std::isfinite(nan_st.commit_timer) &&
                           std::isfinite(nan_st.stuck_timer) &&
                           std::isfinite(nan_st.last_progress_pos.x));
        const auto nan_pos_res = ai::step_obstacle_steer(nan_st, {kNan, 0.0F}, {20.0F, 0.0F}, 1.0F,
                                                         0.1F, cfg, never_blocked);
        WOPE_PROMO2D_CHECK(!nan_pos_res.moved && std::isfinite(nan_pos_res.next_pos.x) &&
                           std::isfinite(nan_pos_res.next_pos.y));
    }

    // -------------------------------------------------------------------------
    // 7. DestructibleLifecycle2D: Intact -> Damaged -> Breaking -> Rubble -> expired
    // -------------------------------------------------------------------------
    {
        components::DestructibleLifecycle2D d{};
        d.hp = 10.0F;
        d.max_hp = 10.0F;
        d.damaged_threshold = 0.55F;
        d.break_duration = 0.30F;
        d.rubble_duration = 1.00F;
        d.smoke_interval = 0.25F;
        d.orbital_hit_cd = 0.20F;

        bool became_damaged = false;
        // Non-lethal hit staying above 55% (10 -> 7)
        WOPE_PROMO2D_CHECK(!components::apply_destructible_damage(d, 3.0F, became_damaged));
        WOPE_PROMO2D_CHECK(!became_damaged);
        WOPE_PROMO2D_CHECK(d.stage == components::DestructibleStage::Intact);
        WOPE_PROMO2D_CHECK(d.hit_flash_timer > 0.0F && d.shake_timer > 0.0F);

        // Step decays timers and outputs alternating +-1px shake
        const auto ev0 = components::step_destructible(d, 0.05F, 2U);
        WOPE_PROMO2D_CHECK(approx_eq(ev0.shake_offset_px, 1.0F));
        WOPE_PROMO2D_CHECK(approx_eq(d.orbital_hit_cd, 0.15F));
        const auto ev1 = components::step_destructible(d, 0.05F, 3U);
        WOPE_PROMO2D_CHECK(approx_eq(ev1.shake_offset_px, -1.0F));

        // Hit crossing 55% threshold (7 -> 5 <= 5.5) -> Damaged
        WOPE_PROMO2D_CHECK(!components::apply_destructible_damage(d, 2.0F, became_damaged));
        WOPE_PROMO2D_CHECK(became_damaged);
        WOPE_PROMO2D_CHECK(d.stage == components::DestructibleStage::Damaged);

        // Paused frame (dt == 0.0F) must be a strict no-op (no smoke emission or state transition).
        d.smoke_timer = 0.0F;
        const auto paused_ev = components::step_destructible(d, 0.0F, 4U, 0.35F, true);
        WOPE_PROMO2D_CHECK(!paused_ev.emit_smoke && !paused_ev.entered_rubble &&
                           !paused_ev.expired && d.smoke_timer == 0.0F);

        // Damaged smoke emission cadence when enabled
        const auto dmg_ev = components::step_destructible(d, 0.30F, 4U, 0.35F, true);
        WOPE_PROMO2D_CHECK(dmg_ev.emit_smoke);

        // Lethal hit -> Breaking
        WOPE_PROMO2D_CHECK(components::apply_destructible_damage(d, 9.0F, became_damaged));
        WOPE_PROMO2D_CHECK(!became_damaged);
        WOPE_PROMO2D_CHECK(d.stage == components::DestructibleStage::Breaking);
        WOPE_PROMO2D_CHECK(d.hp == 0.0F);
        // Subsequent hits ignored during Breaking
        WOPE_PROMO2D_CHECK(!components::apply_destructible_damage(d, 5.0F, became_damaged));

        // Advance through Breaking -> Rubble -> expired
        bool saw_break_smoke = false;
        bool saw_rubble = false;
        bool saw_rubble_smoke = false;
        bool saw_blink_hidden = false;
        bool saw_expired = false;
        for (u32 tick = 0U; tick < 100U && !saw_expired; ++tick) {
            const auto ev = components::step_destructible(d, 0.05F, tick, 0.35F);
            if (d.stage == components::DestructibleStage::Breaking && ev.emit_smoke) {
                saw_break_smoke = true;
            }
            if (ev.entered_rubble) {
                saw_rubble = true;
            }
            if (d.stage == components::DestructibleStage::Rubble && ev.emit_smoke) {
                saw_rubble_smoke = true;
            }
            if (ev.blink_hidden) {
                saw_blink_hidden = true;
            }
            if (ev.expired) {
                saw_expired = true;
            }
        }
        WOPE_PROMO2D_CHECK(saw_break_smoke);
        WOPE_PROMO2D_CHECK(saw_rubble);
        WOPE_PROMO2D_CHECK(saw_rubble_smoke);
        WOPE_PROMO2D_CHECK(saw_blink_hidden);
        WOPE_PROMO2D_CHECK(saw_expired);

        // Non-finite member sanitization in apply_destructible_damage (including inf max_hp * 0).
        const f32 kNanD = std::numeric_limits<f32>::quiet_NaN();
        const f32 kInfD = std::numeric_limits<f32>::infinity();
        components::DestructibleLifecycle2D bad_d{};
        bad_d.hp = kNanD;
        bad_d.max_hp = kInfD;
        bad_d.damaged_threshold = 0.0F;
        bad_d.hit_flash_timer = kNanD;
        bad_d.shake_timer = kNanD;
        bad_d.orbital_hit_cd = kNanD;
        bool bad_dmg = false;
        WOPE_PROMO2D_CHECK(components::apply_destructible_damage(bad_d, 1.0F, bad_dmg));
        WOPE_PROMO2D_CHECK(std::isfinite(bad_d.hp) && std::isfinite(bad_d.max_hp) &&
                           std::isfinite(bad_d.hit_flash_timer) &&
                           std::isfinite(bad_d.shake_timer) &&
                           std::isfinite(bad_d.orbital_hit_cd));
    }

    // -------------------------------------------------------------------------
    // 8. TimedFxBuffer<T>: O(1) ring wrap, swap-pop expiry, Fireball2D spin
    // -------------------------------------------------------------------------
    {
        fx::TimedFxBuffer<CustomTimedFx> buf(4U);
        WOPE_PROMO2D_CHECK(buf.empty() && buf.capacity() == 4U);
        for (u32 i = 1U; i <= 7U; ++i) {
            buf.emit(CustomTimedFx{.life = 0.2F * static_cast<f32>(i),
                                   .max_life = 2.0F,
                                   .id = i,
                                   .accum = 0.0F});
        }
        // Capacity capped at 4; oldest entries (1, 2, 3) overwritten by (5, 6, 7)
        WOPE_PROMO2D_CHECK(buf.size() == 4U);
        bool has_4 = false;
        bool has_5 = false;
        bool has_6 = false;
        bool has_7 = false;
        buf.for_each([&](const CustomTimedFx& fx) {
            has_4 = has_4 || (fx.id == 4U);
            has_5 = has_5 || (fx.id == 5U);
            has_6 = has_6 || (fx.id == 6U);
            has_7 = has_7 || (fx.id == 7U);
        });
        WOPE_PROMO2D_CHECK(has_4 && has_5 && has_6 && has_7);

        // Shrinking a wrapped ring via set_capacity keeps the newest items in ring order (6, 7).
        {
            fx::TimedFxBuffer<CustomTimedFx> shrink_buf(4U);
            for (u32 i = 1U; i <= 7U; ++i) {
                shrink_buf.emit(CustomTimedFx{.life = 1.0F, .max_life = 2.0F, .id = i, .accum = 0.0F});
            }
            shrink_buf.set_capacity(2U);
            WOPE_PROMO2D_CHECK(shrink_buf.size() == 2U && shrink_buf.capacity() == 2U);
            WOPE_PROMO2D_CHECK(shrink_buf.items()[0].id == 6U && shrink_buf.items()[1].id == 7U);
        }

        // Custom step_fn + swap-pop expiry (id 4 has life 0.8, id 5 has 1.0 -> dt=0.85 expires id 4)
        buf.update(0.85F, [](CustomTimedFx& fx, f32 dt) { fx.accum += dt; });
        WOPE_PROMO2D_CHECK(buf.size() == 3U);
        buf.for_each([&](const CustomTimedFx& fx) {
            WOPE_PROMO2D_CHECK(fx.id != 4U);
            WOPE_PROMO2D_CHECK(approx_eq(fx.accum, 0.85F));
        });

        // Fireball2D auto-spin advancement
        fx::TimedFxBuffer<fx::Fireball2D> fireballs(8U);
        fireballs.emit(fx::Fireball2D{
            .center = {32.0F, 32.0F},
            .max_radius = 12.0F,
            .spin = 0.5F,
            .spin_rate = 4.0F,
            .life = 0.5F,
            .max_life = 0.5F,
        });
        fireballs.update(0.25F);
        WOPE_PROMO2D_CHECK(fireballs.size() == 1U);
        WOPE_PROMO2D_CHECK(approx_eq(fireballs.items()[0].spin, 1.5F));
        fireballs.update(0.30F);
        WOPE_PROMO2D_CHECK(fireballs.empty());
    }

    // -------------------------------------------------------------------------
    // 9. SmokePuffBuffer2D: ring wrap, rising sway/drag, stage_index
    // -------------------------------------------------------------------------
    {
        fx::SmokePuffBuffer2D smoke(4U);
        DeterministicRng rng(0x13572468ULL);
        fx::SmokePlumeParams2D params{};
        params.origin = {100.0F, 100.0F};
        params.count = 6U;  // Exceeds capacity 4 -> ring evicts 2 oldest
        params.rise_min = 12.0F;
        params.rise_max = 16.0F;
        params.life_min = 1.0F;
        params.life_max = 1.0F;
        smoke.emit_plume(params, rng);
        WOPE_PROMO2D_CHECK(smoke.size() == 4U);

        // Negative age is clamped to 0 on emit; short max_life (< 0.05F) reaches final stage.
        smoke.clear();
        smoke.emit(fx::SmokePuff2D{
            .pos = {10.0F, 10.0F},
            .vel = {0.0F, -1.0F},
            .age = -0.5F,
            .max_life = 0.02F,
        });
        WOPE_PROMO2D_CHECK(smoke.size() == 1U && smoke.at_oldest(0U).age == 0.0F);
        smoke.update(0.016F, 0.0F, 0.0F);
        WOPE_PROMO2D_CHECK(smoke.size() == 1U);
        WOPE_PROMO2D_CHECK(fx::SmokePuffBuffer2D::stage_index(smoke.at_oldest(0U), 4U) == 3U);

        // Explicit puff to check rise, horizontal drag, and stage_index
        smoke.clear();
        smoke.emit(fx::SmokePuff2D{
            .pos = {50.0F, 50.0F},
            .vel = {10.0F, -15.0F},
            .age = 0.0F,
            .max_life = 1.0F,
            .sway_phase = 0.0F,
            .sway_amp = 0.0F,
            .radius = 4.0F,
        });
        WOPE_PROMO2D_CHECK(fx::SmokePuffBuffer2D::stage_index(smoke.at_oldest(0U), 4U) == 0U);
        smoke.update(0.30F, 2.0F, 2.8F);
        WOPE_PROMO2D_CHECK(smoke.size() == 1U);
        const auto& p1 = smoke.at_oldest(0U);
        WOPE_PROMO2D_CHECK(p1.pos.y < 50.0F);   // Rose upward
        WOPE_PROMO2D_CHECK(p1.vel.x < 10.0F);   // Horizontal drag decayed vel.x
        WOPE_PROMO2D_CHECK(fx::SmokePuffBuffer2D::stage_index(p1, 4U) == 1U);
        smoke.update(0.30F, 2.0F, 2.8F);
        WOPE_PROMO2D_CHECK(fx::SmokePuffBuffer2D::stage_index(smoke.at_oldest(0U), 4U) == 2U);
        smoke.update(0.25F, 2.0F, 2.8F);
        WOPE_PROMO2D_CHECK(fx::SmokePuffBuffer2D::stage_index(smoke.at_oldest(0U), 4U) == 3U);
        smoke.update(0.25F, 2.0F, 2.8F);
        WOPE_PROMO2D_CHECK(smoke.empty());
    }

    // -------------------------------------------------------------------------
    // 10. ParticleBuffer::emit_radial_burst & LayeredParticleBuffer forwarding
    // -------------------------------------------------------------------------
    {
        fx::ParticleBuffer pbuf(32U);
        DeterministicRng rng_a(0xCAFEBABEULL);
        DeterministicRng rng_b(0xCAFEBABEULL);
        const Color col_a{255U, 80U, 40U, 255U};
        const Color col_b{255U, 220U, 120U, 255U};
        pbuf.emit_radial_burst({20.0F, 30.0F}, col_a, col_b, 10U, 10.0F, 20.0F, 0.25F, 0.50F,
                               rng_a, 3U, Vec2{5.0F, 0.0F});
        WOPE_PROMO2D_CHECK(pbuf.size() == 10U);
        u32 count_a = 0U;
        u32 count_b = 0U;
        pbuf.for_each([&](const fx::Particle& p) {
            WOPE_PROMO2D_CHECK(approx_eq(p.pos.x, 20.0F) && approx_eq(p.pos.y, 30.0F));
            WOPE_PROMO2D_CHECK(p.life >= 0.25F && p.life <= 0.5001F);
            WOPE_PROMO2D_CHECK(p.size >= 1U && p.size <= 3U);
            const f32 rel_spd = length(p.vel - Vec2{5.0F, 0.0F});
            WOPE_PROMO2D_CHECK(rel_spd >= 9.99F && rel_spd <= 20.01F);
            if (p.color.g == col_a.g) {
                ++count_a;
            } else if (p.color.g == col_b.g) {
                ++count_b;
            }
        });
        WOPE_PROMO2D_CHECK(count_a == 5U && count_b == 5U);

        fx::LayeredParticleBuffer<2> layered(16U);
        layered.emit_radial_burst(1U, {20.0F, 30.0F}, col_a, col_b, 10U, 10.0F, 20.0F, 0.25F,
                                  0.50F, rng_b, 3U, Vec2{5.0F, 0.0F});
        WOPE_PROMO2D_CHECK(layered.layer(0U).empty());
        WOPE_PROMO2D_CHECK(layered.layer(1U).size() == 10U);
        // Deterministic match against ParticleBuffer with identical seed
        WOPE_PROMO2D_CHECK(approx_eq(layered.layer(1U).at_oldest(0U).vel.x,
                                     pbuf.at_oldest(0U).vel.x));
    }

    // -------------------------------------------------------------------------
    // 11. Screen-FX drivers: SpeedlinesState & DangerPulseState
    // -------------------------------------------------------------------------
    {
        fx::SpeedlinesState sl{};
        WOPE_PROMO2D_CHECK(!sl.active() && sl.intensity() == 0.0F);
        sl.trigger(0.40F, 0.80F, Color{255U, 200U, 100U, 255U});
        WOPE_PROMO2D_CHECK(sl.active());
        WOPE_PROMO2D_CHECK(approx_eq(sl.intensity(0.35F), 0.80F));

        // Weaker trigger must not downgrade active stronger burst
        sl.trigger(0.20F, 0.30F, Color{10U, 20U, 30U, 255U});
        WOPE_PROMO2D_CHECK(approx_eq(sl.peak_intensity, 0.80F));
        WOPE_PROMO2D_CHECK(sl.color.r == 255U);

        // Halfway decay: tail + (1 - tail) * 0.5 = 0.35 + 0.325 = 0.675; 0.8 * 0.675 = 0.54
        sl.update(0.20F);
        WOPE_PROMO2D_CHECK(approx_eq(sl.intensity(0.35F), 0.54F, 1.0e-3F));

        // Stronger trigger overrides color and intensity
        sl.trigger(0.50F, 1.00F, Color{120U, 240U, 255U, 255U});
        WOPE_PROMO2D_CHECK(approx_eq(sl.peak_intensity, 1.00F));
        WOPE_PROMO2D_CHECK(sl.color.r == 120U);

        sl.update(1.0F);
        WOPE_PROMO2D_CHECK(!sl.active() && sl.intensity() == 0.0F);

        // NaN state sanitization for SpeedlinesState & DangerPulseState
        const f32 kNanFx = std::numeric_limits<f32>::quiet_NaN();
        sl.timer = kNanFx;
        sl.peak_intensity = kNanFx;
        WOPE_PROMO2D_CHECK(!sl.active() && sl.intensity() == 0.0F);
        sl.trigger(0.30F, 0.50F, Color{200U, 200U, 255U, 255U});
        WOPE_PROMO2D_CHECK(sl.active() && approx_eq(sl.intensity(), 0.50F));

        // DangerPulseState: framerate-independent exponential smoothing + pulsed output
        fx::DangerPulseState dp_a{};
        fx::DangerPulseState dp_b{};
        for (int i = 0; i < 10; ++i) {
            dp_a.update(1.0F, 0.01F, 8.0F);
        }
        dp_b.update(1.0F, 0.10F, 8.0F);
        WOPE_PROMO2D_CHECK(approx_eq(dp_a.level, dp_b.level, 1.0e-4F));
        WOPE_PROMO2D_CHECK(dp_a.active());

        const f32 p0 = dp_a.pulsed(0.0F);
        const f32 p_hi = dp_a.pulsed(kPi * 0.5F / (7.0F + dp_a.level * 6.0F));
        WOPE_PROMO2D_CHECK(p0 > 0.0F && p0 <= dp_a.level + 1.0e-4F);
        WOPE_PROMO2D_CHECK(p_hi > p0);

        // Decay to zero snaps cleanly to 0.0F
        for (int i = 0; i < 60; ++i) {
            dp_a.update(0.0F, 0.05F, 8.0F);
        }
        WOPE_PROMO2D_CHECK(dp_a.level == 0.0F && !dp_a.active() && dp_a.pulsed(1.0F) == 0.0F);
        dp_b.level = kNanFx;
        WOPE_PROMO2D_CHECK(!dp_b.active());
        dp_b.update(1.0F, 0.10F, 8.0F);
        WOPE_PROMO2D_CHECK(std::isfinite(dp_b.level) && dp_b.level > 0.0F);
        dp_b.clear();
        WOPE_PROMO2D_CHECK(dp_b.level == 0.0F);
    }

    // -------------------------------------------------------------------------
    // 12. Headless Renderer smoke check: 2D FX renderers, SmokePuffBuffer2D, two-tone rain
    // -------------------------------------------------------------------------
    {
        Window window(WindowConfig{
            .title = "Promo2DEcsTest",
            .width = 160U,
            .height = 120U,
            .resizable = false,
            .vsync = false,
        });
        if (window.is_open()) {
            Renderer renderer(RendererConfig{
                .vsync = false,
                .logical_width = 160U,
                .logical_height = 120U,
                .integer_scale = true,
            });
            WOPE_PROMO2D_CHECK(renderer.initialize(window));

            // Create a 4-stage 16x16 cutout smoke strip (64x16)
            PixelBuffer strip(64U, 16U);
            for (u32 st = 0U; st < 4U; ++st) {
                strip.fill_circle(static_cast<i32>(st * 16U + 8U), 8, 5,
                                  Color{140U, 140U, 160U, 255U});
            }
            const auto strip_rgba = strip.take_sanitized(TextureAlphaMode::Cutout);
            const TextureHandle strip_tex =
                renderer.create_texture_rgba(64U, 16U, strip_rgba.data(), TextureAlphaMode::Cutout);
            WOPE_PROMO2D_CHECK(strip_tex.valid());

            fx::TimedFxBuffer<fx::PulseRing2D> rings(8U);
            rings.emit(fx::PulseRing2D{.center = {80.0F, 60.0F}, .max_radius = 18.0F, .life = 0.2F, .max_life = 0.25F});
            rings.emit(fx::PulseRing2D{.center = {5000.0F, 5000.0F}, .max_radius = 18.0F, .life = 0.2F, .max_life = 0.25F});

            fx::TimedFxBuffer<fx::RadialBurst2D> bursts(8U);
            bursts.emit(fx::RadialBurst2D{.center = {60.0F, 60.0F}, .inner_r = 3.0F, .outer_r = 16.0F, .ray_count = 8U, .life = 0.1F, .max_life = 0.18F});

            fx::TimedFxBuffer<fx::Fireball2D> fireballs(8U);
            fireballs.emit(fx::Fireball2D{.center = {100.0F, 60.0F}, .max_radius = 14.0F, .life = 0.4F, .max_life = 0.6F});

            fx::SmokePuffBuffer2D smoke(16U);
            DeterministicRng rng(777ULL);
            smoke.emit_plume(fx::SmokePlumeParams2D{.origin = {80.0F, 70.0F}, .count = 4U}, rng);
            smoke.update(0.1F);

            renderer.begin_frame();
            renderer.clear(Color{12U, 14U, 20U, 255U});
            fx::render_pulse_rings(renderer, rings, {0.0F, 0.0F}, {160.0F, 120.0F});
            fx::render_radial_bursts(renderer, bursts, {0.0F, 0.0F}, {160.0F, 120.0F});
            fx::render_fireballs(renderer, fireballs, {0.0F, 0.0F}, {160.0F, 120.0F});
            smoke.render(renderer, {0.0F, 0.0F}, {160.0F, 120.0F}, strip_tex, {0.0F, 0.0F}, 16U,
                         4U, 1.0F);
            // Headless / invalid texture fallback path
            smoke.render(renderer, {0.0F, 0.0F}, {160.0F, 120.0F}, TextureHandle{}, {0.0F, 0.0F},
                         16U, 4U, 1.0F);
            // Single-tone (default) and two-tone draw_screen_rain
            const RectF area{0.0F, 0.0F, 160.0F, 120.0F};
            fx::draw_screen_rain(renderer, area, 1.25F, 24U, 1.0F, Color{210U, 238U, 255U, 255U});
            fx::draw_screen_rain(renderer, area, 1.25F, 24U, 1.0F, Color{176U, 214U, 246U, 255U},
                                 Color{124U, 168U, 214U, 255U});
            renderer.end_frame();

            renderer.destroy_texture(strip_tex);
            renderer.shutdown();
            window.close();
        }
    }
}

#undef WOPE_PROMO2D_CHECK
