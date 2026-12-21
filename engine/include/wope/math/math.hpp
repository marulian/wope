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

[[nodiscard]] constexpr Vec2 lerp(Vec2 a, Vec2 b, f32 t) noexcept {
    return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

[[nodiscard]] inline Vec2 angle_to_vec2(f32 radians) noexcept {
    return Vec2{std::cos(radians), std::sin(radians)};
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

}  // namespace wope
