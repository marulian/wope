#pragma once

/**
 * @file destructible.hpp
 * @brief Pure-data 2D multi-stage destructible prop lifecycle component and deterministic
 *        damage/step helpers (2D counterpart to 3D `wope::DestructionAnimState`).
 */

#include <algorithm>
#include <cmath>

#include "wope/core/types.hpp"

namespace wope::components {

/// Progressive lifecycle stages for a 2D destructible prop (never instant pop-out).
enum class DestructibleStage : u8 {
    Intact = 0U,
    Damaged = 1U,
    Breaking = 2U,
    Rubble = 3U,
};

/// Pure-data ECS component storing HP, hit-feedback timers, and multi-stage break/rubble timers.
struct DestructibleLifecycle2D {
    DestructibleStage stage{DestructibleStage::Intact};
    f32 hp{10.0F};
    f32 max_hp{10.0F};
    f32 damaged_threshold{0.55F};
    f32 hit_flash_timer{0.0F};
    f32 shake_timer{0.0F};
    f32 orbital_hit_cd{0.0F};
    f32 anim_timer{0.0F};
    f32 break_duration{0.36F};
    f32 rubble_duration{1.85F};
    f32 smoke_timer{0.0F};
    f32 smoke_interval{0.34F};
};

/// Discrete presentation/lifecycle signals produced by `step_destructible` on a single tick.
struct DestructibleStepEvents {
    bool entered_rubble{false};
    bool emit_smoke{false};
    bool expired{false};
    bool blink_hidden{false};
    f32 shake_offset_px{0.0F};
    f32 break_progress{0.0F};
};

/// Applies `amount` damage to a destructible prop.
/// Returns `true` if this hit destroys the prop and transitions it to `DestructibleStage::Breaking`.
/// Sets `out_became_damaged` to `true` when a non-lethal hit crosses `damaged_threshold` from `Intact`.
[[nodiscard]] inline bool apply_destructible_damage(
    DestructibleLifecycle2D& d, f32 amount, bool& out_became_damaged,
    f32 hit_flash_duration = 0.09F, f32 shake_duration = 0.14F,
    f32 break_smoke_delay = 0.16F) noexcept {
    out_became_damaged = false;
    if (d.stage == DestructibleStage::Breaking || d.stage == DestructibleStage::Rubble) {
        return false;
    }
    if (!std::isfinite(amount) || amount <= 0.0F) {
        return false;
    }

    const f32 safe_flash =
        std::isfinite(hit_flash_duration) ? std::max(0.0F, hit_flash_duration) : 0.0F;
    const f32 safe_shake = std::isfinite(shake_duration) ? std::max(0.0F, shake_duration) : 0.0F;
    const f32 safe_smoke_delay =
        std::isfinite(break_smoke_delay) ? std::max(0.0F, break_smoke_delay) : 0.0F;

    if (!std::isfinite(d.max_hp) || d.max_hp < 0.0F) {
        d.max_hp = 0.0F;
    }
    if (!std::isfinite(d.hp)) {
        d.hp = d.max_hp;
    }
    if (!std::isfinite(d.hit_flash_timer) || d.hit_flash_timer < 0.0F) {
        d.hit_flash_timer = 0.0F;
    }
    if (!std::isfinite(d.shake_timer) || d.shake_timer < 0.0F) {
        d.shake_timer = 0.0F;
    }
    if (!std::isfinite(d.orbital_hit_cd) || d.orbital_hit_cd < 0.0F) {
        d.orbital_hit_cd = 0.0F;
    }

    d.hp -= amount;
    d.hit_flash_timer = std::max(d.hit_flash_timer, safe_flash);
    d.shake_timer = std::max(d.shake_timer, safe_shake);

    if (d.hp <= 0.0F) {
        d.hp = 0.0F;
        d.stage = DestructibleStage::Breaking;
        d.anim_timer = 0.0F;
        d.smoke_timer = safe_smoke_delay;
        return true;
    }

    const f32 safe_thresh =
        std::isfinite(d.damaged_threshold) ? std::clamp(d.damaged_threshold, 0.0F, 1.0F) : 0.55F;
    if (d.stage == DestructibleStage::Intact && d.max_hp > 0.0F &&
        d.hp <= d.max_hp * safe_thresh) {
        d.stage = DestructibleStage::Damaged;
        out_became_damaged = true;
    }
    return false;
}

/// Advances destructible timers and lifecycle stages (`Breaking -> Rubble -> expired`).
/// Emits deterministic 1px shake jitter, smoke cadence pulses, and rubble fade-out blink flags.
[[nodiscard]] inline DestructibleStepEvents step_destructible(
    DestructibleLifecycle2D& d, f32 dt, u32 tick_count, f32 blink_window = 0.35F,
    bool emit_damaged_smoke = false) noexcept {
    DestructibleStepEvents ev{};
    if (!std::isfinite(dt) || !(dt > 0.0F)) {
        return ev;
    }

    if (!std::isfinite(d.hit_flash_timer) || d.hit_flash_timer < 0.0F) {
        d.hit_flash_timer = 0.0F;
    }
    if (!std::isfinite(d.orbital_hit_cd) || d.orbital_hit_cd < 0.0F) {
        d.orbital_hit_cd = 0.0F;
    }
    if (!std::isfinite(d.shake_timer) || d.shake_timer < 0.0F) {
        d.shake_timer = 0.0F;
    }
    if (!std::isfinite(d.anim_timer) || d.anim_timer < 0.0F) {
        d.anim_timer = 0.0F;
    }
    if (!std::isfinite(d.smoke_timer)) {
        d.smoke_timer = 0.0F;
    }

    if (d.hit_flash_timer > 0.0F) {
        d.hit_flash_timer = std::max(0.0F, d.hit_flash_timer - dt);
    }
    if (d.orbital_hit_cd > 0.0F) {
        d.orbital_hit_cd = std::max(0.0F, d.orbital_hit_cd - dt);
    }
    if (d.shake_timer > 0.0F) {
        d.shake_timer = std::max(0.0F, d.shake_timer - dt);
        if (d.shake_timer > 0.0F) {
            ev.shake_offset_px = ((tick_count & 1U) == 0U) ? 1.0F : -1.0F;
        }
    }

    const f32 safe_smoke_interval =
        (std::isfinite(d.smoke_interval) && d.smoke_interval > 0.0F) ? d.smoke_interval : 0.0F;

    if (d.stage == DestructibleStage::Intact) {
        return ev;
    }

    if (d.stage == DestructibleStage::Damaged) {
        if (emit_damaged_smoke && safe_smoke_interval > 0.0F) {
            d.smoke_timer -= dt;
            if (d.smoke_timer <= 0.0F) {
                d.smoke_timer = safe_smoke_interval;
                ev.emit_smoke = true;
            }
        }
        return ev;
    }

    if (d.stage == DestructibleStage::Breaking) {
        d.anim_timer += dt;
        const f32 safe_break =
            (std::isfinite(d.break_duration) && d.break_duration > 0.01F) ? d.break_duration : 0.01F;
        ev.break_progress = std::clamp(d.anim_timer / safe_break, 0.0F, 1.0F);

        if (safe_smoke_interval > 0.0F) {
            d.smoke_timer -= dt;
            if (d.smoke_timer <= 0.0F) {
                d.smoke_timer = safe_smoke_interval;
                ev.emit_smoke = true;
            }
        }

        if (d.anim_timer >= safe_break) {
            d.stage = DestructibleStage::Rubble;
            d.anim_timer = 0.0F;
            d.smoke_timer = safe_smoke_interval;
            ev.entered_rubble = true;
        }
        return ev;
    }

    // DestructibleStage::Rubble
    d.anim_timer += dt;
    const f32 safe_rubble =
        (std::isfinite(d.rubble_duration) && d.rubble_duration > 0.01F) ? d.rubble_duration : 0.01F;
    const f32 safe_blink =
        std::isfinite(blink_window) ? std::clamp(blink_window, 0.0F, safe_rubble) : 0.0F;

    if (safe_smoke_interval > 0.0F) {
        d.smoke_timer -= dt;
        if (d.smoke_timer <= 0.0F && d.anim_timer < safe_rubble - safe_blink) {
            d.smoke_timer = safe_smoke_interval;
            ev.emit_smoke = true;
        }
    }

    const f32 rem = safe_rubble - d.anim_timer;
    if (safe_blink > 0.0F && rem <= safe_blink) {
        ev.blink_hidden = ((tick_count / 3U) % 2U) != 0U;
    }
    if (d.anim_timer >= safe_rubble) {
        ev.expired = true;
    }
    return ev;
}

}  // namespace wope::components
