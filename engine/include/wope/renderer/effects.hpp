#pragma once

/**
 * @file effects.hpp
 * @brief Reusable cutout-safe pixel particle/decal ring buffer and procedural explosion FX.
 */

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

/// Draws a layered cutout pixel-art fireball with 6 rotating outer lobes and optional smoke rim.
/// `progress` is normalized in [0, 1] over the fireball's lifetime.
void draw_multi_lobe_fireball(Renderer& renderer, Vec2 center, i32 radius, f32 lobe_spread,
                              f32 spin, f32 progress, const FireballColors& colors = {});

}  // namespace wope::fx
