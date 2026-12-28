#pragma once

/**
 * @file math.hpp
 * @brief Minimal math POD placeholders for transforms, cameras, and rendering.
 *
 * TODO(Phase 1): Implement vector/matrix operations or alias to GLM (glm::vec3, glm::quat, glm::mat4).
 */

#include <algorithm>
#include <cmath>

#include "wope/core/types.hpp"

namespace wope {

struct Vec2 {
    f32 x{0.0F};
    f32 y{0.0F};
};

struct Vec3 {
    f32 x{0.0F};
    f32 y{0.0F};
    f32 z{0.0F};
};

struct Vec4 {
    f32 x{0.0F};
    f32 y{0.0F};
    f32 z{0.0F};
    f32 w{0.0F};
};

struct Quat {
    f32 x{0.0F};
    f32 y{0.0F};
    f32 z{0.0F};
    f32 w{1.0F};
};

struct Mat4 {
    f32 elements[16]{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F,
    };
};

[[nodiscard]] constexpr Vec2 operator+(Vec2 a, Vec2 b) noexcept {
    return Vec2{a.x + b.x, a.y + b.y};
}

[[nodiscard]] constexpr Vec2 operator-(Vec2 a, Vec2 b) noexcept {
    return Vec2{a.x - b.x, a.y - b.y};
}

[[nodiscard]] constexpr Vec2 operator-(Vec2 v) noexcept {
    return Vec2{-v.x, -v.y};
}

[[nodiscard]] constexpr Vec2 operator*(Vec2 v, f32 s) noexcept {
    return Vec2{v.x * s, v.y * s};
}

[[nodiscard]] constexpr Vec2 operator*(f32 s, Vec2 v) noexcept {
    return Vec2{v.x * s, v.y * s};
}

[[nodiscard]] constexpr Vec2 operator/(Vec2 v, f32 s) noexcept {
    return Vec2{v.x / s, v.y / s};
}

constexpr Vec2& operator+=(Vec2& a, Vec2 b) noexcept {
    a.x += b.x;
    a.y += b.y;
    return a;
}

constexpr Vec2& operator-=(Vec2& a, Vec2 b) noexcept {
    a.x -= b.x;
    a.y -= b.y;
    return a;
}

constexpr Vec2& operator*=(Vec2& v, f32 s) noexcept {
    v.x *= s;
    v.y *= s;
    return v;
}

constexpr Vec2& operator/=(Vec2& v, f32 s) noexcept {
    v.x /= s;
    v.y /= s;
    return v;
}

[[nodiscard]] constexpr bool operator==(Vec2 a, Vec2 b) noexcept {
    return a.x == b.x && a.y == b.y;
}

[[nodiscard]] constexpr f32 dot(Vec2 a, Vec2 b) noexcept {
    return a.x * b.x + a.y * b.y;
}

[[nodiscard]] constexpr f32 length_sq(Vec2 v) noexcept {
    return v.x * v.x + v.y * v.y;
}

[[nodiscard]] inline f32 length(Vec2 v) noexcept {
    return std::sqrt(length_sq(v));
}

[[nodiscard]] constexpr f32 distance_sq(Vec2 a, Vec2 b) noexcept {
    return length_sq(b - a);
}

[[nodiscard]] inline f32 distance(Vec2 a, Vec2 b) noexcept {
    return length(b - a);
}

[[nodiscard]] inline Vec2 normalized(Vec2 v) noexcept {
    const f32 len_sq = length_sq(v);
    if (len_sq <= 1.0e-8F) {
        return Vec2{0.0F, 0.0F};
    }
    const f32 inv_len = 1.0F / std::sqrt(len_sq);
    return Vec2{v.x * inv_len, v.y * inv_len};
}

/// Normalizes `v`, returning `fallback` when `v` is near-zero or non-finite.
[[nodiscard]] inline Vec2 normalized_or(Vec2 v, Vec2 fallback = Vec2{1.0F, 0.0F}) noexcept {
    if (!std::isfinite(v.x) || !std::isfinite(v.y)) {
        return fallback;
    }
    const f32 len_sq = length_sq(v);
    if (!std::isfinite(len_sq) || len_sq <= 1.0e-8F) {
        return fallback;
    }
    const f32 inv_len = 1.0F / std::sqrt(len_sq);
    return Vec2{v.x * inv_len, v.y * inv_len};
}

[[nodiscard]] constexpr Vec2 lerp(Vec2 a, Vec2 b, f32 t) noexcept {
    return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

[[nodiscard]] inline Vec2 angle_to_vec2(f32 radians) noexcept {
    return Vec2{std::cos(radians), std::sin(radians)};
}

[[nodiscard]] inline Vec2 rotate_vec2(Vec2 v, f32 radians) noexcept {
    const f32 c = std::cos(radians);
    const f32 s = std::sin(radians);
    return Vec2{v.x * c - v.y * s, v.x * s + v.y * c};
}

/// Linear distance attenuation returning 1.0 within inner_radius and fading to min_gain at outer_radius.
[[nodiscard]] inline f32 compute_distance_attenuation(Vec2 world_pos, Vec2 listener_pos,
                                                      f32 inner_radius, f32 outer_radius,
                                                      f32 min_gain = 0.0F) noexcept {
    const f32 safe_inner = inner_radius > 0.0F ? inner_radius : 0.0F;
    const f32 span = outer_radius - safe_inner;
    const f32 dist = distance(world_pos, listener_pos);
    if (dist <= safe_inner) {
        return 1.0F;
    }
    if (span <= 1.0e-5F) {
        return min_gain;
    }
    const f32 t = 1.0F - (dist - safe_inner) / span;
    if (t <= min_gain) {
        return min_gain;
    }
    return t >= 1.0F ? 1.0F : t;
}

inline constexpr f32 kPi = 3.14159265F;
inline constexpr f32 kTwoPi = 6.28318530F;

[[nodiscard]] constexpr f32 wrap_angle(f32 rad) noexcept {
    while (rad > kPi) {
        rad -= kTwoPi;
    }
    while (rad < -kPi) {
        rad += kTwoPi;
    }
    return rad;
}

[[nodiscard]] constexpr f32 lerp_angle(f32 from, f32 to, f32 t) noexcept {
    return wrap_angle(from + wrap_angle(to - from) * t);
}

/// Shortest signed delta from `from` to `to` on a periodic domain of length `period`
/// (result in `[-period / 2, +period / 2]`). Returns `to - from` when `period <= 0` or
/// non-finite, and `0` when `from` or `to` is non-finite.
[[nodiscard]] inline f32 wrapped_delta(f32 from, f32 to, f32 period) noexcept {
    if (!std::isfinite(from) || !std::isfinite(to)) {
        return 0.0F;
    }
    const f32 raw = to - from;
    if (!std::isfinite(period) || period <= 0.0F) {
        return raw;
    }
    f32 d = std::fmod(raw, period);
    const f32 half = period * 0.5F;
    if (d > half) {
        d -= period;
    } else if (d < -half) {
        d += period;
    }
    return d;
}

/// Shortest unsigned distance between `a` and `b` on a periodic domain of length `period`
/// (result in `[0, period / 2]`). Returns `|a - b|` when `period <= 0`.
[[nodiscard]] inline f32 wrapped_distance(f32 a, f32 b, f32 period) noexcept {
    return std::abs(wrapped_delta(a, b, period));
}

/// Rotates `current_rad` toward `target_rad` along the shortest angular arc by at most
/// `max_delta_rad`, wrapping the result into `[-pi, +pi]`. Finite-guarded.
[[nodiscard]] inline f32 move_toward_angle(f32 current_rad, f32 target_rad,
                                           f32 max_delta_rad) noexcept {
    if (!std::isfinite(current_rad)) {
        return 0.0F;
    }
    const f32 wrapped_cur = wrap_angle(std::fmod(current_rad, kTwoPi));
    if (!std::isfinite(target_rad) || !std::isfinite(max_delta_rad) || max_delta_rad <= 0.0F) {
        return wrapped_cur;
    }
    const f32 delta = wrapped_delta(wrapped_cur, target_rad, kTwoPi);
    if (std::abs(delta) <= max_delta_rad) {
        return wrap_angle(std::fmod(target_rad, kTwoPi));
    }
    return wrap_angle(wrapped_cur + std::clamp(delta, -max_delta_rad, max_delta_rad));
}

/// Framerate-independent exponential smoothing factor `1 - exp(-rate * dt)` clamped to `[0, 1]`.
/// Returns `0` for non-finite or non-positive inputs.
[[nodiscard]] inline f32 exp_decay_factor(f32 rate, f32 dt) noexcept {
    if (!std::isfinite(rate) || !std::isfinite(dt) || rate <= 0.0F || dt <= 0.0F) {
        return 0.0F;
    }
    const f32 exponent = rate * dt;
    if (!std::isfinite(exponent)) {
        return 1.0F;
    }
    return std::clamp(-std::expm1(-exponent), 0.0F, 1.0F);
}

/// Hermite smoothstep interpolation in `[0, 1]` between `edge0` and `edge1`.
/// Supports ascending or descending edges; returns `0` for non-finite inputs.
[[nodiscard]] inline f32 smoothstep(f32 edge0, f32 edge1, f32 x) noexcept {
    if (!std::isfinite(edge0) || !std::isfinite(edge1) || !std::isfinite(x)) {
        return 0.0F;
    }
    const f32 span = edge1 - edge0;
    if (std::abs(span) <= 1.0e-7F) {
        return (x >= edge1) ? 1.0F : 0.0F;
    }
    const f32 t = std::clamp((x - edge0) / span, 0.0F, 1.0F);
    return t * t * (3.0F - 2.0F * t);
}

// --- 3D Vector & Matrix Math (right-handed, column-major Mat4) ---

[[nodiscard]] constexpr Vec3 operator+(Vec3 a, Vec3 b) noexcept {
    return Vec3{a.x + b.x, a.y + b.y, a.z + b.z};
}

[[nodiscard]] constexpr Vec3 operator-(Vec3 a, Vec3 b) noexcept {
    return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

[[nodiscard]] constexpr Vec3 operator-(Vec3 v) noexcept {
    return Vec3{-v.x, -v.y, -v.z};
}

[[nodiscard]] constexpr Vec3 operator*(Vec3 v, f32 s) noexcept {
    return Vec3{v.x * s, v.y * s, v.z * s};
}

[[nodiscard]] constexpr Vec3 operator*(f32 s, Vec3 v) noexcept {
    return Vec3{v.x * s, v.y * s, v.z * s};
}

[[nodiscard]] constexpr Vec3 operator/(Vec3 v, f32 s) noexcept {
    return Vec3{v.x / s, v.y / s, v.z / s};
}

constexpr Vec3& operator+=(Vec3& a, Vec3 b) noexcept {
    a.x += b.x;
    a.y += b.y;
    a.z += b.z;
    return a;
}

constexpr Vec3& operator-=(Vec3& a, Vec3 b) noexcept {
    a.x -= b.x;
    a.y -= b.y;
    a.z -= b.z;
    return a;
}

constexpr Vec3& operator*=(Vec3& v, f32 s) noexcept {
    v.x *= s;
    v.y *= s;
    v.z *= s;
    return v;
}

constexpr Vec3& operator/=(Vec3& v, f32 s) noexcept {
    v.x /= s;
    v.y /= s;
    v.z /= s;
    return v;
}

[[nodiscard]] constexpr bool operator==(Vec3 a, Vec3 b) noexcept {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

[[nodiscard]] constexpr f32 dot(Vec3 a, Vec3 b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

[[nodiscard]] constexpr Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return Vec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

[[nodiscard]] constexpr f32 length_sq(Vec3 v) noexcept {
    return dot(v, v);
}

[[nodiscard]] inline f32 length(Vec3 v) noexcept {
    return std::sqrt(length_sq(v));
}

[[nodiscard]] constexpr f32 distance_sq(Vec3 a, Vec3 b) noexcept {
    return length_sq(b - a);
}

[[nodiscard]] inline f32 distance(Vec3 a, Vec3 b) noexcept {
    return length(b - a);
}

[[nodiscard]] inline Vec3 normalized(Vec3 v) noexcept {
    const f32 len_sq = length_sq(v);
    if (len_sq <= 1.0e-10F) {
        return Vec3{0.0F, 0.0F, 0.0F};
    }
    const f32 inv_len = 1.0F / std::sqrt(len_sq);
    return Vec3{v.x * inv_len, v.y * inv_len, v.z * inv_len};
}

/// Normalizes `v`, returning `fallback` when `v` is near-zero or non-finite.
[[nodiscard]] inline Vec3 normalized_or(Vec3 v, Vec3 fallback = Vec3{0.0F, 0.0F, -1.0F}) noexcept {
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) {
        return fallback;
    }
    const f32 len_sq = length_sq(v);
    if (!std::isfinite(len_sq) || len_sq <= 1.0e-10F) {
        return fallback;
    }
    const f32 inv_len = 1.0F / std::sqrt(len_sq);
    return Vec3{v.x * inv_len, v.y * inv_len, v.z * inv_len};
}

[[nodiscard]] constexpr Vec3 lerp(Vec3 a, Vec3 b, f32 t) noexcept {
    return Vec3{
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
    };
}

[[nodiscard]] constexpr Vec4 operator+(Vec4 a, Vec4 b) noexcept {
    return Vec4{a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
}

[[nodiscard]] constexpr Vec4 operator-(Vec4 a, Vec4 b) noexcept {
    return Vec4{a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w};
}

[[nodiscard]] constexpr Vec4 operator*(Vec4 v, f32 s) noexcept {
    return Vec4{v.x * s, v.y * s, v.z * s, v.w * s};
}

[[nodiscard]] constexpr Vec4 lerp(Vec4 a, Vec4 b, f32 t) noexcept {
    return Vec4{
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
        a.w + (b.w - a.w) * t,
    };
}

[[nodiscard]] constexpr Mat4 mat4_identity() noexcept {
    return Mat4{};
}

[[nodiscard]] constexpr Mat4 mat4_translation(Vec3 t) noexcept {
    Mat4 m{};
    m.elements[12] = t.x;
    m.elements[13] = t.y;
    m.elements[14] = t.z;
    return m;
}

[[nodiscard]] constexpr Mat4 mat4_scale(Vec3 s) noexcept {
    Mat4 m{};
    m.elements[0] = s.x;
    m.elements[5] = s.y;
    m.elements[10] = s.z;
    return m;
}

[[nodiscard]] inline Mat4 mat4_rotation_x(f32 radians) noexcept {
    const f32 c = std::cos(radians);
    const f32 s = std::sin(radians);
    Mat4 m{};
    m.elements[5] = c;
    m.elements[6] = s;
    m.elements[9] = -s;
    m.elements[10] = c;
    return m;
}

[[nodiscard]] inline Mat4 mat4_rotation_y(f32 radians) noexcept {
    const f32 c = std::cos(radians);
    const f32 s = std::sin(radians);
    Mat4 m{};
    m.elements[0] = c;
    m.elements[2] = -s;
    m.elements[8] = s;
    m.elements[10] = c;
    return m;
}

[[nodiscard]] inline Mat4 mat4_rotation_z(f32 radians) noexcept {
    const f32 c = std::cos(radians);
    const f32 s = std::sin(radians);
    Mat4 m{};
    m.elements[0] = c;
    m.elements[1] = s;
    m.elements[4] = -s;
    m.elements[5] = c;
    return m;
}

[[nodiscard]] inline Mat4 mat4_perspective(f32 fov_y_rad, f32 aspect, f32 near_z,
                                           f32 far_z) noexcept {
    Mat4 m{};
    for (f32& e : m.elements) {
        e = 0.0F;
    }
    const f32 safe_aspect = aspect > 1.0e-5F ? aspect : 1.0F;
    const f32 safe_near = near_z > 1.0e-5F ? near_z : 0.1F;
    const f32 safe_far = far_z > safe_near + 1.0e-4F ? far_z : (safe_near + 100.0F);
    const f32 half_tan = std::tan(std::clamp(fov_y_rad, 0.05F, kPi - 0.05F) * 0.5F);
    const f32 f = 1.0F / half_tan;

    m.elements[0] = f / safe_aspect;
    m.elements[5] = f;
    m.elements[10] = (safe_far + safe_near) / (safe_near - safe_far);
    m.elements[11] = -1.0F;
    m.elements[14] = (2.0F * safe_far * safe_near) / (safe_near - safe_far);
    return m;
}

[[nodiscard]] inline Mat4 mat4_look_at(Vec3 eye, Vec3 target, Vec3 up) noexcept {
    Vec3 f = normalized(target - eye);
    if (length_sq(f) <= 1.0e-8F) {
        f = Vec3{0.0F, 0.0F, -1.0F};
    }
    Vec3 s = normalized(cross(f, up));
    if (length_sq(s) <= 1.0e-8F) {
        // Fallback up vectors when looking nearly straight along `up`.
        s = normalized(cross(f, Vec3{0.0F, 0.0F, -1.0F}));
        if (length_sq(s) <= 1.0e-8F) {
            s = normalized(cross(f, Vec3{1.0F, 0.0F, 0.0F}));
        }
    }
    const Vec3 u = cross(s, f);

    Mat4 m{};
    m.elements[0] = s.x;
    m.elements[4] = s.y;
    m.elements[8] = s.z;
    m.elements[12] = -dot(s, eye);

    m.elements[1] = u.x;
    m.elements[5] = u.y;
    m.elements[9] = u.z;
    m.elements[13] = -dot(u, eye);

    m.elements[2] = -f.x;
    m.elements[6] = -f.y;
    m.elements[10] = -f.z;
    m.elements[14] = dot(f, eye);

    m.elements[3] = 0.0F;
    m.elements[7] = 0.0F;
    m.elements[11] = 0.0F;
    m.elements[15] = 1.0F;
    return m;
}

[[nodiscard]] constexpr Mat4 operator*(const Mat4& a, const Mat4& b) noexcept {
    Mat4 out{};
    for (u32 col = 0U; col < 4U; ++col) {
        for (u32 row = 0U; row < 4U; ++row) {
            out.elements[col * 4U + row] =
                a.elements[0U * 4U + row] * b.elements[col * 4U + 0U] +
                a.elements[1U * 4U + row] * b.elements[col * 4U + 1U] +
                a.elements[2U * 4U + row] * b.elements[col * 4U + 2U] +
                a.elements[3U * 4U + row] * b.elements[col * 4U + 3U];
        }
    }
    return out;
}

[[nodiscard]] constexpr Vec4 operator*(const Mat4& m, Vec4 v) noexcept {
    return Vec4{
        m.elements[0] * v.x + m.elements[4] * v.y + m.elements[8] * v.z + m.elements[12] * v.w,
        m.elements[1] * v.x + m.elements[5] * v.y + m.elements[9] * v.z + m.elements[13] * v.w,
        m.elements[2] * v.x + m.elements[6] * v.y + m.elements[10] * v.z + m.elements[14] * v.w,
        m.elements[3] * v.x + m.elements[7] * v.y + m.elements[11] * v.z + m.elements[15] * v.w,
    };
}

[[nodiscard]] constexpr Vec3 transform_point(const Mat4& m, Vec3 p) noexcept {
    return Vec3{
        m.elements[0] * p.x + m.elements[4] * p.y + m.elements[8] * p.z + m.elements[12],
        m.elements[1] * p.x + m.elements[5] * p.y + m.elements[9] * p.z + m.elements[13],
        m.elements[2] * p.x + m.elements[6] * p.y + m.elements[10] * p.z + m.elements[14],
    };
}

[[nodiscard]] constexpr Vec3 transform_vector(const Mat4& m, Vec3 v) noexcept {
    return Vec3{
        m.elements[0] * v.x + m.elements[4] * v.y + m.elements[8] * v.z,
        m.elements[1] * v.x + m.elements[5] * v.y + m.elements[9] * v.z,
        m.elements[2] * v.x + m.elements[6] * v.y + m.elements[10] * v.z,
    };
}

}  // namespace wope
