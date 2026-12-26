#pragma once

/**
 * @file effects.hpp
 * @brief Reusable cutout-safe pixel particle/decal ring buffer and procedural explosion FX.
 */

#include <string>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {
class Renderer;
}

namespace wope::fx {

struct Particle {
    Vec2 pos{0.0F, 0.0F};
    Vec2 vel{0.0F, 0.0F};
    Color color{};
    f32 life{0.0F};
    u8 size{1U};
};

/// Capped ring-evicting buffer for cutout pixel particles or permanent ground decals.
/// Insertion is O(1) even when full, overwriting the oldest entry while preserving draw order.
class ParticleBuffer {
public:
    explicit ParticleBuffer(usize max_count = 0U);

    void set_capacity(usize max_count);
    void clear() noexcept;

    void emit(const Particle& particle);
    void update(f32 dt, f32 drag_rate = 0.0F);
    void render(Renderer& renderer, const Vec2& world_origin, const Vec2& canvas_size,
                f32 pixels_per_unit = 1.0F) const;

    [[nodiscard]] usize size() const noexcept { return count_; }
    [[nodiscard]] usize capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool empty() const noexcept { return count_ == 0U; }

    [[nodiscard]] const Particle& at_oldest(usize index) const noexcept;

    template <typename Fn>
    void for_each(Fn&& fn) const {
        if (count_ == 0U || items_.empty()) {
            return;
        }
        const usize cap = items_.size();
        for (usize i = 0U; i < count_; ++i) {
            fn(items_[(head_ + i) % cap]);
        }
    }

private:
    usize capacity_{0U};
    usize head_{0U};
    usize count_{0U};
    std::vector<Particle> items_{};
};

struct FloatingText {
    Vec2 pos{0.0F, 0.0F};
    Vec2 vel{0.0F, -24.0F};
    std::string text{};
    Color color{255U, 255U, 255U, 255U};
    Color shadow_color{10U, 8U, 16U, 255U};
    f32 life{0.55F};
    i32 scale{1};
};

/// Capped ring-evicting buffer for world-space floating damage, heal, score, or combo text popups.
class FloatingTextBuffer {
public:
    explicit FloatingTextBuffer(usize max_count = 64U);

    void set_capacity(usize max_count);
    void clear() noexcept;

    void emit(FloatingText item);
    void update(f32 dt, f32 vertical_drag = 3.0F);
    void render(Renderer& renderer, const Vec2& world_origin, const Vec2& canvas_size,
                f32 pixels_per_unit = 1.0F) const;

    [[nodiscard]] usize size() const noexcept { return count_; }
    [[nodiscard]] usize capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool empty() const noexcept { return count_ == 0U; }

    [[nodiscard]] const FloatingText& at_oldest(usize index) const noexcept;

    template <typename Fn>
    void for_each(Fn&& fn) const {
        if (count_ == 0U || items_.empty()) {
            return;
        }
        const usize cap = items_.size();
        for (usize i = 0U; i < count_; ++i) {
            fn(items_[(head_ + i) % cap]);
        }
    }

private:
    usize capacity_{0U};
    usize head_{0U};
    usize count_{0U};
    std::vector<FloatingText> items_{};
};

struct FireballColors {
    Color smoke_rim{46U, 42U, 44U, 255U};
    Color outer{212U, 38U, 20U, 255U};
    Color mid{255U, 122U, 22U, 255U};
    Color inner{255U, 214U, 54U, 255U};
    Color core{255U, 250U, 208U, 255U};
};

/// Draws radial pixel-art speed lines expanding from center.
void draw_radial_burst(Renderer& renderer, Vec2 center, f32 inner_r, f32 outer_r, u32 ray_count,
                       f32 phase, Color color);

/// Draws a rotating cutout-safe dashed circle outline (useful for auras, AoEs, and range rings).
void draw_dashed_circle(Renderer& renderer, Vec2 center, f32 radius, Color color,
                        f32 phase = 0.0F, u32 segments = 28U);

/// Draws an expanding two-layer shockwave ring (`progress` normalized in [0, 1]).
void draw_pulse_ring(Renderer& renderer, Vec2 center, f32 max_radius, f32 progress,
                     Color outer_color, Color inner_color = Color{255U, 255U, 255U, 255U});

/// Draws a jagged two-tone pixel lightning bolt between `start` and `end`.
void draw_lightning_bolt(Renderer& renderer, Vec2 start, Vec2 end, Color outer_color,
                         Color core_color = Color{255U, 255U, 255U, 255U}, u32 segments = 6U,
                         f32 jitter_amp = 6.0F, u32 seed = 0U);

/// Draws a layered cutout pixel-art fireball with 6 rotating outer lobes and optional smoke rim.
/// `progress` is normalized in [0, 1] over the fireball's lifetime.
void draw_multi_lobe_fireball(Renderer& renderer, Vec2 center, i32 radius, f32 lobe_spread,
                              f32 spin, f32 progress, const FireballColors& colors = {});

}  // namespace wope::fx
