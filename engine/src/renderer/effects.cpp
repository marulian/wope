#include "wope/renderer/effects.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "wope/core/assert.hpp"
#include "wope/core/rng.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/renderer/bitmap_font.hpp"
#include "wope/renderer/renderer.hpp"

namespace wope::fx {

ParticleBuffer::ParticleBuffer(usize max_count) : capacity_(max_count) {
    if (capacity_ > 0U) {
        items_.reserve(capacity_);
    }
}

void ParticleBuffer::set_capacity(usize max_count) {
    if (max_count == 0U) {
        clear();
        capacity_ = 0U;
        items_.clear();
        return;
    }

    if (count_ == 0U) {
        capacity_ = max_count;
        head_ = 0U;
        items_.clear();
        items_.reserve(capacity_);
        return;
    }

    std::vector<Particle> ordered{};
    const usize keep = std::min(count_, max_count);
    const usize skip = count_ - keep;
    ordered.reserve(max_count);
    const usize cap = items_.size();
    for (usize i = skip; i < count_; ++i) {
        ordered.push_back(items_[(head_ + i) % cap]);
    }
    items_ = std::move(ordered);
    capacity_ = max_count;
    head_ = 0U;
    count_ = items_.size();
}

void ParticleBuffer::clear() noexcept {
    head_ = 0U;
    count_ = 0U;
    items_.clear();
}

void ParticleBuffer::emit(const Particle& particle) {
    if (capacity_ == 0U) {
        return;
    }

    if (items_.size() < capacity_) {
        items_.push_back(particle);
        count_ = items_.size();
        return;
    }

    items_[head_] = particle;
    head_ = (head_ + 1U) % capacity_;
}

void ParticleBuffer::update(f32 dt, f32 drag_rate) {
    if (count_ == 0U || dt <= 0.0F) {
        return;
    }

    if (head_ != 0U) {
        std::rotate(items_.begin(), items_.begin() + static_cast<std::ptrdiff_t>(head_),
                    items_.end());
        head_ = 0U;
    }

    const f32 damp = drag_rate > 0.0F ? std::exp(-drag_rate * dt) : 1.0F;
    usize write = 0U;
    for (usize read = 0U; read < count_; ++read) {
        Particle p = items_[read];
        p.life -= dt;
        if (p.life > 0.0F) {
            p.pos += p.vel * dt;
            if (drag_rate > 0.0F) {
                p.vel *= damp;
            }
            items_[write++] = p;
        }
    }

    items_.resize(write);
    count_ = write;
}

void ParticleBuffer::render(Renderer& renderer, const Vec2& world_origin,
                            const Vec2& canvas_size, f32 pixels_per_unit) const {
    if (count_ == 0U) {
        return;
    }
    const f32 ppu = pixels_per_unit > 0.0F ? pixels_per_unit : 1.0F;
    const usize cap = items_.size();
    for (usize i = 0U; i < count_; ++i) {
        const Particle& p = items_[(head_ + i) % cap];
        const Vec2 cp = components::snap_to_canvas_grid(p.pos * ppu, world_origin);
        const f32 sz = std::max(1.0F, std::round(static_cast<f32>(p.size) * ppu));
        if (!components::is_visible_on_canvas(cp, {sz, sz}, canvas_size)) {
            continue;
        }
        renderer.draw_rect_filled(RectF{cp.x, cp.y, sz, sz}, p.color);
    }
}

const Particle& ParticleBuffer::at_oldest(usize index) const noexcept {
    WOPE_ASSERT(index < count_, "ParticleBuffer::at_oldest index out of range");
    return items_[(head_ + index) % items_.size()];
}

FloatingTextBuffer::FloatingTextBuffer(usize max_count) : capacity_(max_count) {
    if (capacity_ > 0U) {
        items_.reserve(capacity_);
    }
}

void FloatingTextBuffer::set_capacity(usize max_count) {
    if (max_count == 0U) {
        clear();
        capacity_ = 0U;
        items_.clear();
        return;
    }
    if (count_ == 0U) {
        capacity_ = max_count;
        head_ = 0U;
        items_.clear();
        items_.reserve(capacity_);
        return;
    }
    std::vector<FloatingText> ordered{};
    const usize keep = std::min(count_, max_count);
    const usize skip = count_ - keep;
    ordered.reserve(max_count);
    const usize cap = items_.size();
    for (usize i = skip; i < count_; ++i) {
        ordered.push_back(std::move(items_[(head_ + i) % cap]));
    }
    items_ = std::move(ordered);
    capacity_ = max_count;
    head_ = 0U;
    count_ = items_.size();
}

void FloatingTextBuffer::clear() noexcept {
    head_ = 0U;
    count_ = 0U;
    items_.clear();
}

void FloatingTextBuffer::emit(FloatingText item) {
    if (capacity_ == 0U || item.text.empty() || !std::isfinite(item.life) || item.life <= 0.0F ||
        !std::isfinite(item.pos.x) || !std::isfinite(item.pos.y)) {
        return;
    }
    if (!std::isfinite(item.vel.x) || !std::isfinite(item.vel.y)) {
        item.vel = Vec2{0.0F, 0.0F};
    }
    if (items_.size() < capacity_) {
        items_.push_back(std::move(item));
        count_ = items_.size();
        return;
    }
    items_[head_] = std::move(item);
    head_ = (head_ + 1U) % capacity_;
}

void FloatingTextBuffer::update(f32 dt, f32 vertical_drag) {
    if (count_ == 0U || !std::isfinite(dt) || dt <= 0.0F) {
        return;
    }
    if (head_ != 0U) {
        std::rotate(items_.begin(), items_.begin() + static_cast<std::ptrdiff_t>(head_),
                    items_.end());
        head_ = 0U;
    }
    const bool apply_drag = std::isfinite(vertical_drag) && vertical_drag > 0.0F;
    const f32 damp = apply_drag ? std::exp(-vertical_drag * dt) : 1.0F;
    usize write = 0U;
    for (usize read = 0U; read < count_; ++read) {
        FloatingText item = std::move(items_[read]);
        item.life -= dt;
        if (item.life > 0.0F) {
            item.pos += item.vel * dt;
            if (apply_drag) {
                item.vel.y *= damp;
            }
            items_[write++] = std::move(item);
        }
    }
    items_.resize(write);
    count_ = write;
}

void FloatingTextBuffer::render(Renderer& renderer, const Vec2& world_origin,
                                const Vec2& canvas_size, f32 pixels_per_unit) const {
    if (count_ == 0U || canvas_size.x <= 0.0F || canvas_size.y <= 0.0F ||
        !std::isfinite(world_origin.x) || !std::isfinite(world_origin.y) ||
        !std::isfinite(canvas_size.x) || !std::isfinite(canvas_size.y)) {
        return;
    }
    const f32 ppu =
        (std::isfinite(pixels_per_unit) && pixels_per_unit > 0.0F) ? pixels_per_unit : 1.0F;
    const usize cap = items_.size();
    for (usize i = 0U; i < count_; ++i) {
        const FloatingText& item = items_[(head_ + i) % cap];
        const i32 scale = std::max(1, item.scale);
        const Vec2 text_sz = measure_pixel_text(item.text, scale);
        const Vec2 cp = components::snap_to_canvas_grid(item.pos * ppu, world_origin);
        const Vec2 draw_pos{std::round(cp.x - text_sz.x * 0.5F), std::round(cp.y)};
        if (!components::is_visible_on_canvas(draw_pos, text_sz, canvas_size, 8.0F)) {
            continue;
        }
        draw_pixel_text(renderer, {draw_pos.x + 1.0F, draw_pos.y + 1.0F}, item.text,
                        item.shadow_color, scale);
        draw_pixel_text(renderer, draw_pos, item.text, item.color, scale);
    }
}

const FloatingText& FloatingTextBuffer::at_oldest(usize index) const noexcept {
    WOPE_ASSERT(index < count_, "FloatingTextBuffer::at_oldest index out of range");
    return items_[(head_ + index) % items_.size()];
}

void draw_radial_burst(Renderer& renderer, Vec2 center, f32 inner_r, f32 outer_r, u32 ray_count,
                       f32 phase, Color color) {
    if (ray_count == 0U || outer_r <= inner_r) {
        return;
    }
    const f32 step = kTwoPi / static_cast<f32>(ray_count);
    for (u32 i = 0U; i < ray_count; ++i) {
        const f32 ang = static_cast<f32>(i) * step + phase;
        const Vec2 dir = angle_to_vec2(ang);
        renderer.draw_line(center + dir * inner_r, center + dir * outer_r, color);
    }
}

void draw_dashed_circle(Renderer& renderer, Vec2 center, f32 radius, Color color, f32 phase,
                        u32 segments) {
    if (radius <= 0.0F || segments < 2U || !std::isfinite(center.x) || !std::isfinite(center.y) ||
        !std::isfinite(radius) || !std::isfinite(phase)) {
        return;
    }
    const f32 step = kTwoPi / static_cast<f32>(segments);
    for (u32 i = 0U; i < segments; ++i) {
        if ((i & 1U) != 0U) {
            continue;
        }
        const f32 a0 = phase + static_cast<f32>(i) * step;
        const f32 a1 = phase + static_cast<f32>(i + 1U) * step;
        const Vec2 p0{std::round(center.x + std::cos(a0) * radius),
                      std::round(center.y + std::sin(a0) * radius)};
        const Vec2 p1{std::round(center.x + std::cos(a1) * radius),
                      std::round(center.y + std::sin(a1) * radius)};
        renderer.draw_line(p0, p1, color);
    }
}

void draw_pulse_ring(Renderer& renderer, Vec2 center, f32 max_radius, f32 progress,
                     Color outer_color, Color inner_color) {
    if (max_radius <= 0.0F || !std::isfinite(max_radius) || !std::isfinite(progress) ||
        !std::isfinite(center.x) || !std::isfinite(center.y)) {
        return;
    }
    const f32 t = std::clamp(progress, 0.0F, 1.0F);
    const f32 clamped_r = std::min(max_radius * (0.45F + 0.55F * t), 16384.0F);
    const i32 r = std::max<i32>(2, static_cast<i32>(std::round(clamped_r)));
    renderer.draw_circle_outline(center, r, outer_color);
    if (r > 4) {
        renderer.draw_circle_outline(center, r - 2, inner_color);
    }
}

void draw_lightning_bolt(Renderer& renderer, Vec2 start, Vec2 end, Color outer_color,
                         Color core_color, u32 segments, f32 jitter_amp, u32 seed) {
    if (segments == 0U || !std::isfinite(start.x) || !std::isfinite(start.y) ||
        !std::isfinite(end.x) || !std::isfinite(end.y)) {
        return;
    }
    const Vec2 delta = end - start;
    const f32 len = length(delta);
    if (len <= 1.0e-4F || !std::isfinite(len)) {
        return;
    }
    const Vec2 perp{-delta.y / len, delta.x / len};
    const Vec2 core_off{std::round(perp.x), std::round(perp.y)};
    const f32 safe_amp = std::isfinite(jitter_amp) ? std::max(0.0F, jitter_amp) : 0.0F;

    Vec2 prev{std::round(start.x), std::round(start.y)};
    for (u32 seg = 1U; seg <= segments; ++seg) {
        const f32 t = static_cast<f32>(seg) / static_cast<f32>(segments);
        Vec2 cur = lerp(start, end, t);
        if (seg < segments && safe_amp > 0.0F) {
            const u32 h = hash_2d(seg, seed, 0x71A2B3U);
            const f32 sign = ((seg & 1U) == 0U) ? 1.0F : -1.0F;
            const f32 mag = safe_amp * (0.5F + 0.5F * (static_cast<f32>(h & 255U) / 255.0F)) *
                            (1.0F - t * 0.5F);
            cur += perp * (sign * mag);
        }
        cur.x = std::round(cur.x);
        cur.y = std::round(cur.y);
        renderer.draw_line(prev, cur, outer_color);
        renderer.draw_line(prev + core_off, cur + core_off, core_color);
        prev = cur;
    }
}

void draw_multi_lobe_fireball(Renderer& renderer, Vec2 center, i32 radius, f32 lobe_spread,
                              f32 spin, f32 progress, const FireballColors& colors) {
    if (radius <= 0) {
        return;
    }

    constexpr std::array<f32, 6> kLobeAngles = {0.0F, 1.05F, 2.09F, 3.14F, 4.19F, 5.24F};
    constexpr std::array<f32, 6> kLobeScales = {0.68F, 0.58F, 0.72F, 0.62F, 0.70F, 0.56F};

    auto draw_lobes = [&](i32 base_r, f32 spread, i32 extra_r, Color col) {
        renderer.draw_circle_filled(center, base_r + extra_r, col);
        for (usize i = 0U; i < kLobeAngles.size(); ++i) {
            const Vec2 off{
                std::cos(kLobeAngles[i] + spin) * spread,
                std::sin(kLobeAngles[i] + spin) * spread * 0.88F,
            };
            const i32 lr = std::max(
                1, static_cast<i32>(static_cast<f32>(base_r) * kLobeScales[i]) + extra_r);
            renderer.draw_circle_filled(center + off, lr, col);
        }
    };

    if (progress > 0.38F) {
        draw_lobes(radius, lobe_spread, 4, colors.smoke_rim);
    }

    draw_lobes(radius, lobe_spread, 0, colors.outer);

    const i32 mid_r = std::max(2, static_cast<i32>(static_cast<f32>(radius) * 0.78F));
    draw_lobes(mid_r, lobe_spread * 0.82F, 0, colors.mid);

    if (progress < 0.78F) {
        const i32 inner_r = std::max(2, static_cast<i32>(static_cast<f32>(radius) * 0.56F));
        draw_lobes(inner_r, lobe_spread * 0.58F, 0, colors.inner);
    }

    if (progress < 0.42F) {
        const i32 core_r = std::max(2, static_cast<i32>(static_cast<f32>(radius) * 0.36F));
        renderer.draw_circle_filled(center, core_r, colors.core);
    }
}

}  // namespace wope::fx
