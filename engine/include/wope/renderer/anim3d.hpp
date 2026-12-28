#pragma once

/**
 * @file anim3d.hpp
 * @brief Header-only deterministic 3D procedural animation, spring physics, bipedal gait,
 *        and multi-stage prop destruction math helpers (rollback-safe, zero allocations).
 */

#include <algorithm>
#include <cmath>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace wope {

/// Composes a column-major TRS transform using Y-X-Z Euler order (yaw, pitch, roll).
[[nodiscard]] inline Mat4 mat4_trs(Vec3 position, Vec3 euler_xyz_rad,
                                   Vec3 scale = Vec3{1.0F, 1.0F, 1.0F}) noexcept {
    return mat4_translation(position) * mat4_rotation_y(euler_xyz_rad.y) *
           mat4_rotation_x(euler_xyz_rad.x) * mat4_rotation_z(euler_xyz_rad.z) *
           mat4_scale(scale);
}

/// Unconditionally stable 1D damped spring (implicit Euler) for suspension pitch/roll/heave,
/// turret/weapon recoil, and landing squash.
struct Spring1D {
    f32 value{0.0F};
    f32 velocity{0.0F};

    void reset(f32 v = 0.0F) noexcept {
        value = std::isfinite(v) ? v : 0.0F;
        velocity = 0.0F;
    }

    void impulse(f32 dv) noexcept {
        if (std::isfinite(dv)) {
            velocity += dv;
        }
    }

    /// Advances the spring toward `target` using implicit Euler integration.
    /// Safe and unconditionally stable for any non-negative `stiffness` and `damping`.
    f32 step(f32 target, f32 stiffness, f32 damping, f32 dt) noexcept {
        if (!std::isfinite(value)) {
            value = std::isfinite(target) ? target : 0.0F;
        }
        if (!std::isfinite(velocity)) {
            velocity = 0.0F;
        }
        if (!std::isfinite(dt) || dt <= 0.0F) {
            return value;
        }
        const f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
        const f32 safe_target = std::isfinite(target) ? target : value;
        const f32 k = (std::isfinite(stiffness) && stiffness > 0.0F) ? stiffness : 0.0F;
        const f32 c = (std::isfinite(damping) && damping > 0.0F) ? damping : 0.0F;

        const f32 denom = 1.0F + safe_dt * c + safe_dt * safe_dt * k;
        if (!std::isfinite(denom) || denom <= 0.0F) {
            velocity = 0.0F;
            value = safe_target;
            return value;
        }
        const f32 next_vel = (velocity + safe_dt * k * (safe_target - value)) / denom;
        const f32 next_val = value + safe_dt * next_vel;
        if (!std::isfinite(next_vel) || !std::isfinite(next_val)) {
            velocity = 0.0F;
            value = safe_target;
            return value;
        }
        velocity = next_vel;
        value = next_val;
        return value;
    }
};

/// Deterministic bipedal running/walking gait phase generator with footstep trigger detection.
struct GaitCycle {
    f32 phase{0.0F};
    f32 speed{0.0F};
    i32 foot_side{0};  // -1 = left footstrike, +1 = right footstrike, 0 = none yet

    void reset() noexcept {
        phase = 0.0F;
        speed = 0.0F;
        foot_side = 0;
    }

    /// Advances the gait phase from world speed and full stride length (2 steps per cycle).
    /// Returns true on the tick a footstep strikes; sets `foot_side` (-1 left, +1 right)
    /// and optionally writes it to `out_foot_side`.
    bool advance(f32 speed_world, f32 stride_length, f32 dt,
                 i32* out_foot_side = nullptr) noexcept {
        if (!std::isfinite(speed_world) || !std::isfinite(stride_length) || !std::isfinite(dt) ||
            dt <= 0.0F || stride_length <= 1.0e-4F) {
            return false;
        }
        const f32 safe_speed = std::max(0.0F, speed_world);
        speed = safe_speed;
        if (safe_speed <= 1.0e-4F) {
            return false;
        }

        const f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
        const f32 prev_phase = std::isfinite(phase) ? phase : 0.0F;
        const f32 dphase = (safe_speed / stride_length) * kTwoPi * safe_dt;
        const f32 raw_phase = prev_phase + dphase;
        if (!std::isfinite(dphase) || !std::isfinite(raw_phase)) {
            phase = 0.0F;
            return false;
        }

        bool triggered = false;
        if (raw_phase >= kTwoPi) {
            triggered = true;
            foot_side = -1;
            phase = std::fmod(raw_phase, kTwoPi);
            if (!std::isfinite(phase)) {
                phase = 0.0F;
            } else if (phase < 0.0F) {
                phase += kTwoPi;
            }
        } else {
            if (prev_phase < kPi && raw_phase >= kPi) {
                triggered = true;
                foot_side = 1;
            }
            phase = raw_phase;
        }

        if (triggered && out_foot_side != nullptr) {
            *out_foot_side = foot_side;
        }
        return triggered;
    }

    [[nodiscard]] f32 stride_intensity() const noexcept {
        if (!std::isfinite(speed) || speed <= 0.0F) {
            return 0.0F;
        }
        return std::clamp(speed, 0.0F, 1.0F);
    }

    [[nodiscard]] f32 left_leg_angle(f32 max_rad = 0.65F) const noexcept {
        return std::sin(phase) * max_rad * stride_intensity();
    }

    [[nodiscard]] f32 right_leg_angle(f32 max_rad = 0.65F) const noexcept {
        return -std::sin(phase) * max_rad * stride_intensity();
    }

    [[nodiscard]] f32 left_arm_angle(f32 max_rad = 0.55F) const noexcept {
        return -std::sin(phase) * max_rad * stride_intensity();
    }

    [[nodiscard]] f32 right_arm_angle(f32 max_rad = 0.55F) const noexcept {
        return std::sin(phase) * max_rad * stride_intensity();
    }

    [[nodiscard]] f32 body_bob(f32 amplitude = 0.14F) const noexcept {
        return std::abs(std::sin(phase)) * amplitude * stride_intensity();
    }

    [[nodiscard]] f32 torso_twist(f32 max_rad = 0.16F) const noexcept {
        return std::sin(phase) * max_rad * stride_intensity();
    }

    [[nodiscard]] f32 forward_lean(f32 max_rad = 0.22F) const noexcept {
        return max_rad * stride_intensity();
    }
};

/// Reusable multi-stage prop destruction animation driver (impact hop -> topple/squash -> lingering smoke).
struct DestructionAnimState {
    bool active{false};
    bool destroyed{false};
    f32 collapse_t{0.0F};
    f32 smoke_timer{0.0F};
    f32 smoke_emit_acc{0.0F};
    f32 fall_dir_x{1.0F};
    f32 fall_dir_z{0.0F};
    f32 spin_rate{3.2F};
    f32 collapse_duration{0.42F};
    f32 smoke_interval{0.16F};

    void reset() noexcept {
        active = false;
        destroyed = false;
        collapse_t = 0.0F;
        smoke_timer = 0.0F;
        smoke_emit_acc = 0.0F;
    }

    void trigger(f32 hit_dir_x, f32 hit_dir_z, f32 smoke_duration = 2.4F) noexcept {
        f32 dx = std::isfinite(hit_dir_x) ? hit_dir_x : 1.0F;
        f32 dz = std::isfinite(hit_dir_z) ? hit_dir_z : 0.0F;
        const f32 len_sq = dx * dx + dz * dz;
        if (len_sq > 1.0e-6F) {
            const f32 inv_len = 1.0F / std::sqrt(len_sq);
            dx *= inv_len;
            dz *= inv_len;
        } else {
            dx = 1.0F;
            dz = 0.0F;
        }
        fall_dir_x = dx;
        fall_dir_z = dz;
        active = true;
        destroyed = true;
        collapse_t = 0.0F;
        smoke_timer = (std::isfinite(smoke_duration) && smoke_duration > 0.0F) ? smoke_duration : 0.0F;
        smoke_emit_acc = 0.0F;
    }

    /// Advances collapse progress and smoke timer; returns true when a lingering smoke puff should spawn.
    bool update(f32 dt) noexcept {
        if (!active || !std::isfinite(dt) || dt <= 0.0F) {
            return false;
        }
        const f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
        const f32 dur =
            (std::isfinite(collapse_duration) && collapse_duration > 0.05F) ? collapse_duration : 0.42F;
        const f32 prev_t = std::isfinite(collapse_t) ? collapse_t : 0.0F;
        collapse_t = std::clamp(prev_t + safe_dt / dur, 0.0F, 1.0F);

        if (!std::isfinite(smoke_timer)) {
            smoke_timer = 0.0F;
        }
        if (!std::isfinite(smoke_emit_acc)) {
            smoke_emit_acc = 0.0F;
        }

        bool emit_smoke_now = false;
        if (smoke_timer > 0.0F) {
            smoke_timer = std::max(0.0F, smoke_timer - safe_dt);
            smoke_emit_acc += safe_dt;
            const f32 interval =
                (std::isfinite(smoke_interval) && smoke_interval > 0.02F) ? smoke_interval : 0.16F;
            if (smoke_emit_acc >= interval) {
                smoke_emit_acc -= interval;
                emit_smoke_now = true;
            }
        }

        if (collapse_t >= 1.0F && smoke_timer <= 0.0F) {
            active = false;
        }
        return emit_smoke_now;
    }

    /// Accelerating topple angle in radians (0 -> ~86 deg).
    [[nodiscard]] f32 tilt_angle() const noexcept {
        const f32 t = std::isfinite(collapse_t) ? std::clamp(collapse_t, 0.0F, 1.0F) : 0.0F;
        return (t * t) * (kPi * 0.48F);
    }

    /// Vertical squash factor over collapse (1.0 -> 0.18).
    [[nodiscard]] f32 squash_y() const noexcept {
        const f32 t = std::isfinite(collapse_t) ? std::clamp(collapse_t, 0.0F, 1.0F) : 0.0F;
        return 1.0F - 0.82F * smoothstep(0.25F, 1.0F, t);
    }

    /// Vertical impact hop + rubble settle offset.
    [[nodiscard]] f32 offset_y() const noexcept {
        const f32 t = std::isfinite(collapse_t) ? std::clamp(collapse_t, 0.0F, 1.0F) : 0.0F;
        return std::sin(t * kPi) * 0.35F - 0.22F * (t * t);
    }

    /// Yaw orientation (radians) matching the normalized fall direction.
    [[nodiscard]] f32 fall_yaw() const noexcept {
        if (!std::isfinite(fall_dir_x) || !std::isfinite(fall_dir_z)) {
            return 0.0F;
        }
        return std::atan2(fall_dir_x, fall_dir_z);
    }

    /// Composes a world-space topple/squash/hop collapse matrix around `origin`.
    [[nodiscard]] Mat4 compose_collapse_matrix(Vec3 origin, f32 lateral_expand = 0.0F,
                                               f32 min_squash_y = 0.18F) const noexcept {
        const f32 t = std::isfinite(collapse_t) ? std::clamp(collapse_t, 0.0F, 1.0F) : 0.0F;
        const f32 safe_ox = std::isfinite(origin.x) ? origin.x : 0.0F;
        const f32 safe_oy = std::isfinite(origin.y) ? origin.y : 0.0F;
        const f32 safe_oz = std::isfinite(origin.z) ? origin.z : 0.0F;
        const f32 safe_expand =
            (std::isfinite(lateral_expand) && lateral_expand > 0.0F) ? lateral_expand : 0.0F;
        const f32 safe_min_sy =
            std::isfinite(min_squash_y) ? std::clamp(min_squash_y, 0.01F, 1.0F) : 0.18F;

        const f32 hop_y = std::max(0.0F, offset_y());
        const f32 sy = std::max(safe_min_sy, squash_y());
        const f32 sxz = 1.0F + safe_expand * t;
        const f32 yaw = fall_yaw();
        return mat4_translation(Vec3{safe_ox, safe_oy + hop_y, safe_oz}) *
               mat4_rotation_y(yaw) * mat4_rotation_x(tilt_angle()) * mat4_rotation_y(-yaw) *
               mat4_scale(Vec3{sxz, sy, sxz});
    }
};

/// Deterministic 3D ballistic debris/prop body with gravity, floor bounce restitution,
/// horizontal bounce/slide friction, and angular tumble spin (rollback-safe, zero allocations).
struct BallisticBody3D {
    Vec3 offset{0.0F, 0.0F, 0.0F};
    Vec3 velocity{0.0F, 0.0F, 0.0F};
    Vec3 rot{0.0F, 0.0F, 0.0F};
    Vec3 spin{0.0F, 0.0F, 0.0F};
    f32 gravity{15.0F};
    f32 restitution{0.32F};
    f32 bounce_friction{0.62F};
    f32 slide_friction{0.80F};
    f32 spin_damping{0.58F};

    void reset() noexcept {
        offset = {0.0F, 0.0F, 0.0F};
        velocity = {0.0F, 0.0F, 0.0F};
        rot = {0.0F, 0.0F, 0.0F};
        spin = {0.0F, 0.0F, 0.0F};
    }

    void launch(Vec3 initial_vel, Vec3 initial_spin) noexcept {
        offset = {0.0F, 0.0F, 0.0F};
        rot = {0.0F, 0.0F, 0.0F};
        velocity = {
            std::isfinite(initial_vel.x) ? initial_vel.x : 0.0F,
            std::isfinite(initial_vel.y) ? initial_vel.y : 0.0F,
            std::isfinite(initial_vel.z) ? initial_vel.z : 0.0F,
        };
        spin = {
            std::isfinite(initial_spin.x) ? initial_spin.x : 0.0F,
            std::isfinite(initial_spin.y) ? initial_spin.y : 0.0F,
            std::isfinite(initial_spin.z) ? initial_spin.z : 0.0F,
        };
    }

    void step(f32 dt, f32 floor_offset_y = 0.0F) noexcept {
        if (!std::isfinite(dt) || dt <= 0.0F) {
            return;
        }
        const auto sanitize_v3 = [](Vec3& v) noexcept {
            if (!std::isfinite(v.x)) {
                v.x = 0.0F;
            }
            if (!std::isfinite(v.y)) {
                v.y = 0.0F;
            }
            if (!std::isfinite(v.z)) {
                v.z = 0.0F;
            }
        };
        sanitize_v3(offset);
        sanitize_v3(velocity);
        sanitize_v3(rot);
        sanitize_v3(spin);

        const f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
        const f32 safe_floor = std::isfinite(floor_offset_y) ? floor_offset_y : 0.0F;
        const f32 safe_grav = std::isfinite(gravity) ? gravity : 15.0F;
        const f32 safe_rest =
            std::isfinite(restitution) ? std::clamp(restitution, 0.0F, 1.0F) : 0.32F;
        const f32 safe_bfric =
            std::isfinite(bounce_friction) ? std::clamp(bounce_friction, 0.0F, 1.0F) : 0.62F;
        const f32 safe_sfric =
            std::isfinite(slide_friction) ? std::clamp(slide_friction, 0.0F, 1.0F) : 0.80F;
        const f32 safe_sdamp =
            std::isfinite(spin_damping) ? std::clamp(spin_damping, 0.0F, 1.0F) : 0.58F;

        const f32 grav_step = std::max(0.0F, safe_grav) * safe_dt;
        const f32 rest_v = std::max(0.5F, grav_step * 1.5F);
        const bool was_grounded =
            (offset.y <= safe_floor + 1.0e-5F) && (velocity.y <= 0.0F) && (velocity.y >= -rest_v);
        if (was_grounded) {
            offset.y = safe_floor;
            velocity.y = 0.0F;
            offset.x += velocity.x * safe_dt;
            offset.z += velocity.z * safe_dt;
            const f32 slide = std::pow(safe_sfric, safe_dt * 60.0F);
            velocity.x *= slide;
            velocity.z *= slide;
            spin *= slide;
            if (std::abs(velocity.x) < 1.0e-4F) {
                velocity.x = 0.0F;
            }
            if (std::abs(velocity.z) < 1.0e-4F) {
                velocity.z = 0.0F;
            }
            if (length_sq(spin) < 1.0e-6F) {
                spin = {0.0F, 0.0F, 0.0F};
            }
        } else {
            velocity.y -= safe_grav * safe_dt;
            offset += velocity * safe_dt;
            if (offset.y <= safe_floor) {
                offset.y = safe_floor;
                const f32 rebound_v = -velocity.y * safe_rest;
                if (velocity.y < -rest_v && rebound_v > grav_step) {
                    velocity.y = rebound_v;
                    velocity.x *= safe_bfric;
                    velocity.z *= safe_bfric;
                    spin *= safe_sdamp;
                } else {
                    velocity.y = 0.0F;
                    velocity.x *= safe_sfric;
                    velocity.z *= safe_sfric;
                    spin *= safe_sfric;
                }
            }
        }
        rot += spin * safe_dt;
    }
};

/// Tuning parameters for ChassisSpringRig3D (stiffness, damping, and angle/heave clamps).
struct ChassisSpringParams3D {
    f32 pitch_k{140.0F};
    f32 pitch_c{14.0F};
    f32 max_pitch_rad{0.22F};
    f32 roll_k{120.0F};
    f32 roll_c{12.5F};
    f32 max_roll_rad{0.20F};
    f32 heave_k{200.0F};
    f32 heave_c{16.0F};
    f32 max_heave{0.14F};
    f32 yaw_k{180.0F};
    f32 yaw_c{12.5F};
    f32 max_yaw_rad{0.18F};
};

/// Four-DOF damped vehicle suspension & recoil rig (pitch, roll, vertical heave, yaw wobble).
struct ChassisSpringRig3D {
    Spring1D pitch{};
    Spring1D roll{};
    Spring1D heave{};
    Spring1D yaw_wobble{};

    void reset() noexcept {
        pitch.reset();
        roll.reset();
        heave.reset();
        yaw_wobble.reset();
    }

    void impulse(f32 dpitch, f32 droll, f32 dheave = 0.0F, f32 dyaw = 0.0F) noexcept {
        pitch.impulse(dpitch);
        roll.impulse(droll);
        heave.impulse(dheave);
        yaw_wobble.impulse(dyaw);
    }

    void step(f32 target_pitch, f32 target_roll, f32 target_heave,
              const ChassisSpringParams3D& params, f32 dt, f32 target_yaw = 0.0F) noexcept {
        (void)pitch.step(target_pitch, params.pitch_k, params.pitch_c, dt);
        (void)roll.step(target_roll, params.roll_k, params.roll_c, dt);
        (void)heave.step(target_heave, params.heave_k, params.heave_c, dt);
        (void)yaw_wobble.step(target_yaw, params.yaw_k, params.yaw_c, dt);
    }

    /// Composes the clamped local suspension transform.
    /// Set `forward_is_pos_x = true` for +X-forward/+Z-right meshes (`Rz(p) * Rx(r)`),
    /// or `false` for -Z-forward/+X-right meshes (`Rx(p) * Rz(-r)`).
    /// In both conventions, `+pitch` lifts the nose (`+Y`) and `+roll` banks right-hand around
    /// `+Forward` (the right side drops toward `-Y`).
    [[nodiscard]] Mat4 local_matrix(const ChassisSpringParams3D& params,
                                    bool forward_is_pos_x = false) const noexcept {
        const auto safe_clamp = [](f32 v, f32 limit) noexcept -> f32 {
            if (!std::isfinite(v)) {
                return 0.0F;
            }
            const f32 lim = (std::isfinite(limit) && limit >= 0.0F) ? limit : 0.0F;
            return std::clamp(v, -lim, lim);
        };
        const f32 p = safe_clamp(pitch.value, params.max_pitch_rad);
        const f32 r = safe_clamp(roll.value, params.max_roll_rad);
        const f32 h = safe_clamp(heave.value, params.max_heave);
        const f32 y = safe_clamp(yaw_wobble.value, params.max_yaw_rad);
        const Mat4 base = mat4_translation(Vec3{0.0F, h, 0.0F}) * mat4_rotation_y(y);
        if (forward_is_pos_x) {
            return base * mat4_rotation_z(p) * mat4_rotation_x(r);
        }
        return base * mat4_rotation_x(p) * mat4_rotation_z(-r);
    }
};

}  // namespace wope
