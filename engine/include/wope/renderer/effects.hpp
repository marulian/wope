#pragma once

/**
 * @file effects.hpp
 * @brief Reusable cutout-safe pixel particle/decal ring buffer and procedural explosion FX.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string>
#include <vector>

#include "wope/core/assert.hpp"
#include "wope/core/rng.hpp"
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
    ParticleBuffer() = default;
    explicit ParticleBuffer(usize max_count);

    void set_capacity(usize max_count);
    void clear() noexcept;

    void emit(const Particle& particle);
    void emit_radial_burst(Vec2 origin, Color color_a, Color color_b, u32 count, f32 speed_min,
                           f32 speed_max, f32 life_min, f32 life_max, DeterministicRng& rng,
                           u8 max_size = 2U, Vec2 base_vel = Vec2{0.0F, 0.0F});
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

/// Fixed-layer array of independent ring-evicting `ParticleBuffer`s for multi-elevation games
/// (e.g., ground vs. overpass bridge layers) so bursts on one layer never evict another layer.
template <usize LayerCount>
class LayeredParticleBuffer {
    static_assert(LayerCount > 0U, "LayeredParticleBuffer requires at least one layer");

public:
    explicit LayeredParticleBuffer(usize capacity_per_layer = 0U) {
        for (auto& buf : layers_) {
            buf.set_capacity(capacity_per_layer);
        }
    }

    explicit LayeredParticleBuffer(const std::array<usize, LayerCount>& capacities) {
        for (usize i = 0U; i < LayerCount; ++i) {
            layers_[i].set_capacity(capacities[i]);
        }
    }

    void set_capacity(usize layer_index, usize max_count) {
        if (layer_index < LayerCount) {
            layers_[layer_index].set_capacity(max_count);
        }
    }

    void clear() noexcept {
        for (auto& buf : layers_) {
            buf.clear();
        }
    }

    void emit(usize layer_index, const Particle& particle) {
        if (layer_index < LayerCount) {
            layers_[layer_index].emit(particle);
        }
    }

    void emit_radial_burst(usize layer_index, Vec2 origin, Color color_a, Color color_b, u32 count,
                           f32 speed_min, f32 speed_max, f32 life_min, f32 life_max,
                           DeterministicRng& rng, u8 max_size = 2U,
                           Vec2 base_vel = Vec2{0.0F, 0.0F}) {
        if (layer_index < LayerCount) {
            layers_[layer_index].emit_radial_burst(origin, color_a, color_b, count, speed_min,
                                                   speed_max, life_min, life_max, rng, max_size,
                                                   base_vel);
        }
    }

    void update(f32 dt, f32 drag_rate = 0.0F) {
        for (auto& buf : layers_) {
            buf.update(dt, drag_rate);
        }
    }

    void render_layer(usize layer_index, Renderer& renderer, const Vec2& world_origin,
                      const Vec2& canvas_size, f32 pixels_per_unit = 1.0F) const {
        if (layer_index < LayerCount) {
            layers_[layer_index].render(renderer, world_origin, canvas_size, pixels_per_unit);
        }
    }

    [[nodiscard]] static constexpr usize layer_count() noexcept { return LayerCount; }

    [[nodiscard]] ParticleBuffer& layer(usize layer_index) noexcept {
        WOPE_ASSERT(layer_index < LayerCount, "LayeredParticleBuffer layer_index out of bounds");
        return layers_[layer_index < LayerCount ? layer_index : (LayerCount - 1U)];
    }

    [[nodiscard]] const ParticleBuffer& layer(usize layer_index) const noexcept {
        WOPE_ASSERT(layer_index < LayerCount, "LayeredParticleBuffer layer_index out of bounds");
        return layers_[layer_index < LayerCount ? layer_index : (LayerCount - 1U)];
    }

    [[nodiscard]] usize total_size() const noexcept {
        usize sum = 0U;
        for (const auto& buf : layers_) {
            sum += buf.size();
        }
        return sum;
    }

    [[nodiscard]] bool empty() const noexcept { return total_size() == 0U; }

private:
    std::array<ParticleBuffer, LayerCount> layers_{};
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

/// Fixed-capacity O(1) ring-evicting timed VFX buffer with swap-pop expiry and zero steady-state
/// heap allocations. Works with any POD struct exposing `f32 life` and `f32 max_life`.
template <typename T>
class TimedFxBuffer {
public:
    explicit TimedFxBuffer(usize max_count = 64U) : capacity_(max_count) {
        if (capacity_ > 0U) {
            items_.reserve(capacity_);
        }
    }

    void set_capacity(usize max_count) {
        capacity_ = max_count;
        if (capacity_ == 0U) {
            items_.clear();
            write_cursor_ = 0U;
            return;
        }
        if (items_.empty()) {
            items_.reserve(capacity_);
            write_cursor_ = 0U;
            return;
        }
        const usize old_size = items_.size();
        const usize start = (write_cursor_ < old_size) ? write_cursor_ : 0U;
        if (old_size > capacity_ || start != 0U) {
            std::vector<T> ordered{};
            const usize keep = std::min(old_size, capacity_);
            const usize skip = old_size - keep;
            ordered.reserve(capacity_);
            for (usize i = skip; i < old_size; ++i) {
                ordered.push_back(items_[(start + i) % old_size]);
            }
            items_ = std::move(ordered);
            write_cursor_ = 0U;
        } else {
            items_.reserve(capacity_);
        }
    }

    void clear() noexcept {
        items_.clear();
        write_cursor_ = 0U;
    }

    void emit(const T& item) {
        if (capacity_ == 0U || !std::isfinite(item.life) || item.life <= 0.0F) {
            return;
        }
        if (items_.size() < capacity_) {
            items_.push_back(item);
            return;
        }
        items_[write_cursor_] = item;
        write_cursor_ = (write_cursor_ + 1U) % capacity_;
    }

    void update(f32 dt) noexcept {
        if (items_.empty() || !std::isfinite(dt) || dt <= 0.0F) {
            return;
        }
        usize i = 0U;
        while (i < items_.size()) {
            T& fx = items_[i];
            fx.life -= dt;
            if (fx.life <= 0.0F) {
                fx = items_.back();
                items_.pop_back();
            } else {
                if constexpr (requires(T& item, f32 d) { item.spin += item.spin_rate * d; }) {
                    fx.spin += fx.spin_rate * dt;
                }
                ++i;
            }
        }
        if (items_.size() < capacity_ || write_cursor_ >= items_.size()) {
            write_cursor_ = 0U;
        }
    }

    template <typename StepFn>
    void update(f32 dt, StepFn&& step_fn) {
        if (items_.empty() || !std::isfinite(dt) || dt <= 0.0F) {
            return;
        }
        usize i = 0U;
        while (i < items_.size()) {
            T& fx = items_[i];
            fx.life -= dt;
            if (fx.life <= 0.0F) {
                fx = items_.back();
                items_.pop_back();
            } else {
                step_fn(fx, dt);
                ++i;
            }
        }
        if (items_.size() < capacity_ || write_cursor_ >= items_.size()) {
            write_cursor_ = 0U;
        }
    }

    template <typename Fn>
    void for_each(Fn&& fn) const {
        for (const T& item : items_) {
            fn(item);
        }
    }

    template <typename Fn>
    void for_each_mut(Fn&& fn) {
        for (T& item : items_) {
            fn(item);
        }
    }

    [[nodiscard]] usize size() const noexcept { return items_.size(); }
    [[nodiscard]] usize capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }
    [[nodiscard]] std::span<const T> items() const noexcept { return items_; }

private:
    usize capacity_{0U};
    usize write_cursor_{0U};
    std::vector<T> items_{};
};

struct PulseRing2D {
    Vec2 center{0.0F, 0.0F};
    f32 max_radius{24.0F};
    Color outer{255U, 255U, 255U, 255U};
    Color inner{255U, 255U, 255U, 255U};
    f32 life{0.25F};
    f32 max_life{0.25F};
};

struct RadialBurst2D {
    Vec2 center{0.0F, 0.0F};
    f32 inner_r{4.0F};
    f32 outer_r{20.0F};
    f32 phase{0.0F};
    u32 ray_count{8U};
    Color color{255U, 255U, 255U, 255U};
    f32 life{0.18F};
    f32 max_life{0.18F};
};

struct Fireball2D {
    Vec2 center{0.0F, 0.0F};
    f32 max_radius{24.0F};
    f32 spin{0.0F};
    f32 spin_rate{3.8F};
    f32 life{0.6F};
    f32 max_life{0.6F};
    FireballColors colors{};
};

/// Renders all visible pulse rings snapped to the 1:1 native pixel grid with viewport culling.
void render_pulse_rings(Renderer& renderer, const TimedFxBuffer<PulseRing2D>& buffer,
                        Vec2 world_origin, Vec2 canvas_size, f32 pixels_per_unit = 1.0F);

/// Renders all visible radial bursts snapped to the 1:1 native pixel grid with viewport culling.
void render_radial_bursts(Renderer& renderer, const TimedFxBuffer<RadialBurst2D>& buffer,
                          Vec2 world_origin, Vec2 canvas_size, f32 pixels_per_unit = 1.0F);

/// Renders all visible fireballs snapped to the 1:1 native pixel grid with viewport culling.
void render_fireballs(Renderer& renderer, const TimedFxBuffer<Fireball2D>& buffer,
                      Vec2 world_origin, Vec2 canvas_size, f32 pixels_per_unit = 1.0F);

struct SmokePuff2D {
    Vec2 pos{0.0F, 0.0F};
    Vec2 vel{0.0F, 0.0F};
    f32 age{0.0F};
    f32 max_life{2.0F};
    f32 sway_phase{0.0F};
    f32 sway_amp{3.5F};
    f32 radius{4.0F};
    u8 palette_row{0U};
    bool flip_x{false};
    Color fallback_dark{42U, 38U, 48U, 255U};
    Color fallback_mid{92U, 88U, 102U, 255U};
    Color fallback_light{166U, 162U, 178U, 255U};
};

struct SmokePlumeParams2D {
    Vec2 origin{0.0F, 0.0F};
    u32 count{4U};
    Vec2 spread{5.0F, 3.0F};
    f32 horizontal_speed{4.0F};
    f32 rise_min{9.0F};
    f32 rise_max{17.0F};
    f32 life_min{1.4F};
    f32 life_max{2.3F};
    f32 sway_amp_min{2.5F};
    f32 sway_amp_max{5.5F};
    f32 radius{4.0F};
    u8 palette_row{0U};
    Color fallback_dark{42U, 38U, 48U, 255U};
    Color fallback_mid{92U, 88U, 102U, 255U};
    Color fallback_light{166U, 162U, 178U, 255U};
};

/// Capped O(1) ring-evicting rising 2D smoke plume buffer with horizontal sway, exponential drag,
/// progressive stage index calculation (`0..stage_count-1`), and single-blit cutout sprite strip
/// rendering snapped to the 1:1 native pixel grid.
class SmokePuffBuffer2D {
public:
    explicit SmokePuffBuffer2D(usize max_count = 160U);

    void set_capacity(usize max_count);
    void clear() noexcept;

    void emit(const SmokePuff2D& puff);
    void emit_plume(const SmokePlumeParams2D& params, DeterministicRng& rng);
    void update(f32 dt, f32 horizontal_drag = 1.2F, f32 sway_freq = 2.8F) noexcept;

    /// Computes the progressive stage index in `[0, stage_count - 1]` from `puff.age / puff.max_life`.
    [[nodiscard]] static u32 stage_index(const SmokePuff2D& puff, u32 stage_count = 4U) noexcept;

    /// Renders all visible smoke puffs snapped to the 1:1 native pixel grid.
    /// When `atlas_tex.valid()`, performs a single cutout `draw_texture` blit per puff from
    /// `(strip_origin_px.x + stage * cell_size, strip_origin_px.y + row * cell_size)`.
    /// When `palette_row_count > 0`, `puff.palette_row` is clamped to `[0, palette_row_count - 1]`.
    /// Falls back to a single circle primitive when `atlas_tex` is invalid.
    void render(Renderer& renderer, Vec2 world_origin, Vec2 canvas_size, TextureHandle atlas_tex,
                Vec2 strip_origin_px, u32 cell_size = 16U, u32 stage_count = 4U,
                f32 pixels_per_unit = 1.0F, u32 palette_row_count = 0U) const;

    [[nodiscard]] usize size() const noexcept { return count_; }
    [[nodiscard]] usize capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool empty() const noexcept { return count_ == 0U; }

    [[nodiscard]] const SmokePuff2D& at_oldest(usize index) const noexcept;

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
    std::vector<SmokePuff2D> items_{};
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
