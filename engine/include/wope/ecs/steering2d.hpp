#pragma once

/**
 * @file steering2d.hpp
 * @brief Deterministic zero-allocation 2D obstacle-avoidance steering with 11-angle fan detour,
 *        corner-commit deeper-lookahead hysteresis, axis-slide fallback, and anti-stuck watchdog.
 */

#include <algorithm>
#include <array>
#include <cmath>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace wope::ai {

/// Pure-data rollback-serializable steering memory for an actor navigating around 2D obstacles.
struct ObstacleSteerState {
    f32 stuck_timer{0.0F};
    f32 commit_timer{0.0F};
    i8 bias{1};  // +1 or -1 preferred detour side
    Vec2 last_progress_pos{0.0F, 0.0F};
};

/// Tuning parameters for `step_obstacle_steer`.
struct ObstacleSteerConfig {
    f32 lookahead_min{4.5F};
    f32 commit_duration{0.35F};
    f32 blocked_commit_duration{0.45F};
    f32 stuck_commit_duration{0.55F};
    f32 stuck_interval{0.45F};
    f32 min_progress_sq{12.0F};
    f32 arrival_epsilon{1.0e-3F};
};

/// Result of a single deterministic obstacle-avoidance steering step.
struct SteerStepResult {
    Vec2 next_pos{0.0F, 0.0F};
    Vec2 dir{0.0F, 0.0F};
    bool moved{false};
    bool flipped_bias{false};
};

/// Advances an actor from `pos` toward `target` by up to `step_dist` while avoiding obstacles
/// reported by `is_blocked(Vec2 candidate_pos) -> bool`.
/// Zero heap allocations; deterministic given identical inputs and `ObstacleSteerState`.
template <typename BlockedFn>
[[nodiscard]] SteerStepResult step_obstacle_steer(
    ObstacleSteerState& state, Vec2 pos, Vec2 target, f32 step_dist, f32 dt,
    const ObstacleSteerConfig& cfg,
    BlockedFn&& is_blocked) noexcept(noexcept(static_cast<bool>(is_blocked(pos)))) {
    SteerStepResult result{.next_pos = pos, .dir = Vec2{0.0F, 0.0F}, .moved = false, .flipped_bias = false};

    if (!std::isfinite(pos.x) || !std::isfinite(pos.y)) {
        result.next_pos = Vec2{0.0F, 0.0F};
        return result;
    }
    if (!std::isfinite(target.x) || !std::isfinite(target.y) || !std::isfinite(step_dist) ||
        !(step_dist > 0.0F) || !std::isfinite(dt) || !(dt > 0.0F)) {
        return result;
    }

    if (!std::isfinite(state.commit_timer) || state.commit_timer < 0.0F) {
        state.commit_timer = 0.0F;
    }
    if (!std::isfinite(state.stuck_timer) || state.stuck_timer < 0.0F) {
        state.stuck_timer = 0.0F;
    }
    if (!std::isfinite(state.last_progress_pos.x) || !std::isfinite(state.last_progress_pos.y)) {
        state.last_progress_pos = pos;
    }

    const f32 safe_dt = dt;
    if (state.commit_timer > 0.0F) {
        state.commit_timer = std::max(0.0F, state.commit_timer - safe_dt);
    }
    if (state.bias == 0) {
        state.bias = 1;
    } else {
        state.bias = (state.bias > 0) ? i8{1} : i8{-1};
    }

    const Vec2 to_target = target - pos;
    const f32 dist_to_target = length(to_target);
    const f32 arrival_eps = std::isfinite(cfg.arrival_epsilon) ? std::max(0.0F, cfg.arrival_epsilon) : 1.0e-3F;
    if (!std::isfinite(dist_to_target) || dist_to_target <= arrival_eps) {
        result.dir = normalized_or(to_target, Vec2{0.0F, 0.0F});
        return result;
    }

    const Vec2 desired_dir = to_target / dist_to_target;
    result.dir = desired_dir;
    const f32 clamped_step = std::min(step_dist, dist_to_target);
    const f32 bias_sign = (state.bias >= 0) ? 1.0F : -1.0F;

    // 11-angle candidate fan covering up to ~117 deg wall-follow angles so actors glide
    // smoothly around flat walls and corners without oscillating.
    static constexpr std::array<f32, 11> kUncommittedOffsets = {
        0.0F, 0.45F, -0.45F, 0.90F, -0.90F, 1.35F, -1.35F, 1.65F, -1.65F, 2.05F, -2.05F,
    };
    static constexpr std::array<f32, 11> kCommittedOffsets = {
        0.0F, 0.45F, 0.90F, 1.35F, 1.65F, 2.05F, -0.45F, -0.90F, -1.35F, -1.65F, -2.05F,
    };

    const bool committed = (state.commit_timer > 0.0F);
    const auto& angle_offsets = committed ? kCommittedOffsets : kUncommittedOffsets;
    const f32 base_angle = std::atan2(desired_dir.y, desired_dir.x);

    const f32 lookahead_min = std::isfinite(cfg.lookahead_min) ? std::max(0.0F, cfg.lookahead_min) : 4.5F;
    const f32 lookahead = std::max(clamped_step, lookahead_min);
    const f32 probe_dist = std::min(dist_to_target, lookahead);
    const f32 commit_mid = std::min(dist_to_target, lookahead * 2.0F);
    const f32 commit_far = std::min(dist_to_target, lookahead * 3.5F);

    const f32 commit_dur = std::isfinite(cfg.commit_duration) ? std::max(0.0F, cfg.commit_duration) : 0.35F;

    for (usize ai = 0U; ai < angle_offsets.size(); ++ai) {
        const f32 raw_offset = angle_offsets[ai];
        const f32 offset = raw_offset * bias_sign;

        if (ai == 0U && committed) {
            // Corner-commit deeper-lookahead hysteresis: stay on the detour unless a deeper
            // corridor along desired_dir is completely clear.
            const Vec2 mid_probe = pos + desired_dir * commit_mid;
            const Vec2 far_probe = pos + desired_dir * commit_far;
            if (static_cast<bool>(is_blocked(mid_probe)) ||
                static_cast<bool>(is_blocked(far_probe))) {
                continue;
            }
        }

        const f32 ang = base_angle + offset;
        const Vec2 dir{std::cos(ang), std::sin(ang)};
        const Vec2 cand = pos + dir * clamped_step;
        const Vec2 probe = pos + dir * probe_dist;
        const bool need_probe = (std::abs(raw_offset) <= 0.50F);

        if (!static_cast<bool>(is_blocked(cand)) &&
            (!need_probe || !static_cast<bool>(is_blocked(probe)))) {
            result.next_pos = cand;
            result.dir = dir;
            result.moved = true;
            if (ai >= 1U) {
                if (raw_offset < 0.0F) {
                    state.bias = static_cast<i8>(-static_cast<i32>(state.bias));
                    result.flipped_bias = true;
                }
                state.commit_timer = std::max(state.commit_timer, commit_dur);
            }
            break;
        }
    }

    // Axis-slide fallback when squeezed tightly between obstacles.
    if (!result.moved) {
        const Vec2 slide_x{pos.x + desired_dir.x * clamped_step, pos.y};
        const Vec2 slide_y{pos.x, pos.y + desired_dir.y * clamped_step};
        if (std::abs(desired_dir.x) > 0.05F && !static_cast<bool>(is_blocked(slide_x))) {
            result.next_pos = slide_x;
            result.dir = Vec2{desired_dir.x >= 0.0F ? 1.0F : -1.0F, 0.0F};
            result.moved = true;
        } else if (std::abs(desired_dir.y) > 0.05F && !static_cast<bool>(is_blocked(slide_y))) {
            result.next_pos = slide_y;
            result.dir = Vec2{0.0F, desired_dir.y >= 0.0F ? 1.0F : -1.0F};
            result.moved = true;
        }
    }

    if (!result.moved) {
        const f32 blocked_dur = std::isfinite(cfg.blocked_commit_duration)
                                    ? std::max(0.0F, cfg.blocked_commit_duration)
                                    : 0.45F;
        state.bias = static_cast<i8>(-static_cast<i32>(state.bias));
        state.commit_timer = std::max(state.commit_timer, blocked_dur);
        result.flipped_bias = true;
    }

    // Anti-stuck progress watchdog: flips detour bias if actor fails to make net progress.
    const f32 stuck_interval =
        std::isfinite(cfg.stuck_interval) ? std::max(0.0F, cfg.stuck_interval) : 0.45F;
    if (stuck_interval > 0.0F && safe_dt > 0.0F) {
        state.stuck_timer += safe_dt;
        if (state.stuck_timer >= stuck_interval) {
            const f32 min_prog_sq =
                std::isfinite(cfg.min_progress_sq) ? std::max(0.0F, cfg.min_progress_sq) : 12.0F;
            if (distance_sq(result.next_pos, state.last_progress_pos) < min_prog_sq) {
                const f32 stuck_dur = std::isfinite(cfg.stuck_commit_duration)
                                          ? std::max(0.0F, cfg.stuck_commit_duration)
                                          : 0.55F;
                if (!result.flipped_bias) {
                    state.bias = static_cast<i8>(-static_cast<i32>(state.bias));
                    result.flipped_bias = true;
                }
                state.commit_timer = std::max(state.commit_timer, stuck_dur);
            }
            state.last_progress_pos = result.next_pos;
            state.stuck_timer = 0.0F;
        }
    }

    return result;
}

}  // namespace wope::ai
