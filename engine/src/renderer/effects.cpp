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

void ParticleBuffer::emit_radial_burst(Vec2 origin, Color color_a, Color color_b, u32 count,
                                       f32 speed_min, f32 speed_max, f32 life_min, f32 life_max,
                                       DeterministicRng& rng, u8 max_size, Vec2 base_vel) {
    if (capacity_ == 0U || count == 0U || !std::isfinite(origin.x) || !std::isfinite(origin.y)) {
        return;
    }
    const f32 safe_smin = std::isfinite(speed_min) ? std::max(0.0F, speed_min) : 0.0F;
    const f32 safe_smax = std::isfinite(speed_max) ? std::max(0.0F, speed_max) : safe_smin;
    const f32 lo_speed = std::min(safe_smin, safe_smax);
    const f32 hi_speed = std::max(safe_smin, safe_smax);

    const f32 safe_lmin = std::isfinite(life_min) ? std::max(0.01F, life_min) : 0.01F;
    const f32 safe_lmax = std::isfinite(life_max) ? std::max(0.01F, life_max) : safe_lmin;
    const f32 lo_life = std::min(safe_lmin, safe_lmax);
    const f32 hi_life = std::max(safe_lmin, safe_lmax);

    const Vec2 safe_vel = (std::isfinite(base_vel.x) && std::isfinite(base_vel.y))
                              ? base_vel
                              : Vec2{0.0F, 0.0F};
    const u8 safe_max_sz = std::max<u8>(1U, max_size);

    for (u32 i = 0U; i < count; ++i) {
        const f32 ang = rng.next_unit_f32() * kTwoPi;
        const f32 spd = lo_speed + rng.next_unit_f32() * (hi_speed - lo_speed);
        const f32 life = lo_life + rng.next_unit_f32() * (hi_life - lo_life);
        const Color col = ((i & 1U) == 0U) ? color_a : color_b;
        const u8 sz = (safe_max_sz <= 1U)
                          ? u8{1U}
                          : static_cast<u8>(1U + rng.next_range(static_cast<u32>(safe_max_sz)));
        emit(Particle{
            .pos = origin,
            .vel = Vec2{safe_vel.x + std::cos(ang) * spd, safe_vel.y + std::sin(ang) * spd},
            .color = col,
            .life = life,
            .size = sz,
        });
    }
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

void render_pulse_rings(Renderer& renderer, const TimedFxBuffer<PulseRing2D>& buffer,
                        Vec2 world_origin, Vec2 canvas_size, f32 pixels_per_unit) {
    if (buffer.empty() || canvas_size.x <= 0.0F || canvas_size.y <= 0.0F ||
        !std::isfinite(world_origin.x) || !std::isfinite(world_origin.y) ||
        !std::isfinite(canvas_size.x) || !std::isfinite(canvas_size.y)) {
        return;
    }
    const f32 ppu =
        (std::isfinite(pixels_per_unit) && pixels_per_unit > 0.0F) ? pixels_per_unit : 1.0F;
    buffer.for_each([&](const PulseRing2D& pr) {
        if (!std::isfinite(pr.center.x) || !std::isfinite(pr.center.y) ||
            !std::isfinite(pr.max_radius) || pr.max_radius <= 0.0F) {
            return;
        }
        const f32 denom = (std::isfinite(pr.max_life) && pr.max_life > 0.001F) ? pr.max_life : 0.001F;
        const f32 progress = 1.0F - std::clamp(pr.life / denom, 0.0F, 1.0F);
        const f32 scaled_r = pr.max_radius * ppu;
        const Vec2 c = components::snap_to_canvas_grid(pr.center * ppu, world_origin);
        if (!components::is_visible_on_canvas({c.x - scaled_r, c.y - scaled_r},
                                              {scaled_r * 2.0F, scaled_r * 2.0F}, canvas_size,
                                              4.0F)) {
            return;
        }
        draw_pulse_ring(renderer, c, scaled_r, progress, pr.outer, pr.inner);
    });
}

void render_radial_bursts(Renderer& renderer, const TimedFxBuffer<RadialBurst2D>& buffer,
                          Vec2 world_origin, Vec2 canvas_size, f32 pixels_per_unit) {
    if (buffer.empty() || canvas_size.x <= 0.0F || canvas_size.y <= 0.0F ||
        !std::isfinite(world_origin.x) || !std::isfinite(world_origin.y) ||
        !std::isfinite(canvas_size.x) || !std::isfinite(canvas_size.y)) {
        return;
    }
    const f32 ppu =
        (std::isfinite(pixels_per_unit) && pixels_per_unit > 0.0F) ? pixels_per_unit : 1.0F;
    buffer.for_each([&](const RadialBurst2D& rb) {
        if (rb.ray_count == 0U || !std::isfinite(rb.center.x) || !std::isfinite(rb.center.y) ||
            !std::isfinite(rb.inner_r) || !std::isfinite(rb.outer_r) ||
            !std::isfinite(rb.phase)) {
            return;
        }
        const f32 denom = (std::isfinite(rb.max_life) && rb.max_life > 0.001F) ? rb.max_life : 0.001F;
        const f32 progress = 1.0F - std::clamp(rb.life / denom, 0.0F, 1.0F);
        const f32 scaled_in = rb.inner_r * ppu;
        const f32 scaled_out = rb.outer_r * ppu;
        const f32 bound_r = std::max(0.0F, std::max(scaled_in, scaled_out));
        const Vec2 c = components::snap_to_canvas_grid(rb.center * ppu, world_origin);
        if (!components::is_visible_on_canvas({c.x - bound_r, c.y - bound_r},
                                              {bound_r * 2.0F, bound_r * 2.0F}, canvas_size,
                                              4.0F)) {
            return;
        }
        const f32 inner = scaled_in + (scaled_out - scaled_in) * (progress * 0.55F);
        const f32 outer = scaled_in + (scaled_out - scaled_in) * (0.45F + 0.55F * progress);
        draw_radial_burst(renderer, c, inner, outer, rb.ray_count, rb.phase, rb.color);
    });
}

void render_fireballs(Renderer& renderer, const TimedFxBuffer<Fireball2D>& buffer,
                      Vec2 world_origin, Vec2 canvas_size, f32 pixels_per_unit) {
    if (buffer.empty() || canvas_size.x <= 0.0F || canvas_size.y <= 0.0F ||
        !std::isfinite(world_origin.x) || !std::isfinite(world_origin.y) ||
        !std::isfinite(canvas_size.x) || !std::isfinite(canvas_size.y)) {
        return;
    }
    const f32 ppu =
        (std::isfinite(pixels_per_unit) && pixels_per_unit > 0.0F) ? pixels_per_unit : 1.0F;
    buffer.for_each([&](const Fireball2D& fb) {
        if (!std::isfinite(fb.center.x) || !std::isfinite(fb.center.y) ||
            !std::isfinite(fb.max_radius) || fb.max_radius <= 0.0F || !std::isfinite(fb.spin)) {
            return;
        }
        const f32 denom = (std::isfinite(fb.max_life) && fb.max_life > 0.001F) ? fb.max_life : 0.001F;
        const f32 progress = 1.0F - std::clamp(fb.life / denom, 0.0F, 1.0F);
        const f32 raw_scaled_r = fb.max_radius * ppu;
        if (!std::isfinite(raw_scaled_r) || raw_scaled_r <= 0.0F) {
            return;
        }
        const f32 scaled_r = std::min(raw_scaled_r, 16384.0F);
        const Vec2 c = components::snap_to_canvas_grid(fb.center * ppu, world_origin);
        const f32 cull_r = scaled_r * 1.65F + 6.0F;
        if (!components::is_visible_on_canvas({c.x - cull_r, c.y - cull_r},
                                              {cull_r * 2.0F, cull_r * 2.0F}, canvas_size, 2.0F)) {
            return;
        }
        const i32 radius_px = std::max<i32>(1, static_cast<i32>(std::round(scaled_r)));
        draw_multi_lobe_fireball(renderer, c, radius_px, scaled_r * 0.45F, fb.spin, progress,
                                 fb.colors);
    });
}

SmokePuffBuffer2D::SmokePuffBuffer2D(usize max_count) : capacity_(max_count) {
    if (capacity_ > 0U) {
        items_.reserve(capacity_);
    }
}

void SmokePuffBuffer2D::set_capacity(usize max_count) {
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
    std::vector<SmokePuff2D> ordered{};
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

void SmokePuffBuffer2D::clear() noexcept {
    head_ = 0U;
    count_ = 0U;
    items_.clear();
}

void SmokePuffBuffer2D::emit(const SmokePuff2D& puff) {
    if (capacity_ == 0U || !std::isfinite(puff.pos.x) || !std::isfinite(puff.pos.y) ||
        !std::isfinite(puff.max_life) || puff.max_life <= 0.0F || !std::isfinite(puff.age) ||
        puff.age >= puff.max_life) {
        return;
    }
    SmokePuff2D safe = puff;
    safe.age = std::max(0.0F, safe.age);
    if (!std::isfinite(safe.vel.x) || !std::isfinite(safe.vel.y)) {
        safe.vel = Vec2{0.0F, 0.0F};
    }
    if (!std::isfinite(safe.sway_phase)) {
        safe.sway_phase = 0.0F;
    }
    if (!std::isfinite(safe.sway_amp)) {
        safe.sway_amp = 0.0F;
    }
    if (!std::isfinite(safe.radius) || safe.radius < 1.0F) {
        safe.radius = 1.0F;
    }
    if (items_.size() < capacity_) {
        items_.push_back(safe);
        count_ = items_.size();
        return;
    }
    items_[head_] = safe;
    head_ = (head_ + 1U) % capacity_;
}

void SmokePuffBuffer2D::emit_plume(const SmokePlumeParams2D& params, DeterministicRng& rng) {
    if (capacity_ == 0U || params.count == 0U || !std::isfinite(params.origin.x) ||
        !std::isfinite(params.origin.y)) {
        return;
    }
    const f32 spread_x = std::isfinite(params.spread.x) ? std::max(0.0F, params.spread.x) : 0.0F;
    const f32 spread_y = std::isfinite(params.spread.y) ? std::max(0.0F, params.spread.y) : 0.0F;
    const f32 horiz_spd =
        std::isfinite(params.horizontal_speed) ? std::max(0.0F, params.horizontal_speed) : 0.0F;

    const f32 rmin = std::isfinite(params.rise_min) ? std::max(0.0F, params.rise_min) : 0.0F;
    const f32 rmax = std::isfinite(params.rise_max) ? std::max(0.0F, params.rise_max) : rmin;
    const f32 rise_lo = std::min(rmin, rmax);
    const f32 rise_hi = std::max(rmin, rmax);

    const f32 lmin = std::isfinite(params.life_min) ? std::max(0.05F, params.life_min) : 0.05F;
    const f32 lmax = std::isfinite(params.life_max) ? std::max(0.05F, params.life_max) : lmin;
    const f32 life_lo = std::min(lmin, lmax);
    const f32 life_hi = std::max(lmin, lmax);

    const f32 smin =
        std::isfinite(params.sway_amp_min) ? std::max(0.0F, params.sway_amp_min) : 0.0F;
    const f32 smax =
        std::isfinite(params.sway_amp_max) ? std::max(0.0F, params.sway_amp_max) : smin;
    const f32 sway_lo = std::min(smin, smax);
    const f32 sway_hi = std::max(smin, smax);

    const f32 base_radius =
        (std::isfinite(params.radius) && params.radius > 1.0F) ? params.radius : 1.0F;

    for (u32 i = 0U; i < params.count; ++i) {
        const f32 ox = (rng.next_unit_f32() - 0.5F) * 2.0F * spread_x;
        const f32 oy = (rng.next_unit_f32() - 0.5F) * 2.0F * spread_y;
        const f32 vx = (rng.next_unit_f32() - 0.5F) * 2.0F * horiz_spd;
        const f32 vy = -(rise_lo + rng.next_unit_f32() * (rise_hi - rise_lo));
        const f32 life = life_lo + rng.next_unit_f32() * (life_hi - life_lo);
        const f32 sway_phase = rng.next_unit_f32() * kTwoPi;
        const f32 sway_amp = sway_lo + rng.next_unit_f32() * (sway_hi - sway_lo);
        const f32 radius = base_radius * (0.85F + rng.next_unit_f32() * 0.35F);
        emit(SmokePuff2D{
            .pos = Vec2{params.origin.x + ox, params.origin.y + oy},
            .vel = Vec2{vx, vy},
            .age = 0.0F,
            .max_life = life,
            .sway_phase = sway_phase,
            .sway_amp = sway_amp,
            .radius = radius,
            .palette_row = params.palette_row,
            .flip_x = (rng.next_range(2U) != 0U),
            .fallback_dark = params.fallback_dark,
            .fallback_mid = params.fallback_mid,
            .fallback_light = params.fallback_light,
        });
    }
}

void SmokePuffBuffer2D::update(f32 dt, f32 horizontal_drag, f32 sway_freq) noexcept {
    if (count_ == 0U || !std::isfinite(dt) || dt <= 0.0F) {
        return;
    }
    if (head_ != 0U) {
        std::rotate(items_.begin(), items_.begin() + static_cast<std::ptrdiff_t>(head_),
                    items_.end());
        head_ = 0U;
    }

    const bool apply_drag = std::isfinite(horizontal_drag) && horizontal_drag > 0.0F;
    const f32 damp = apply_drag ? std::exp(-horizontal_drag * dt) : 1.0F;
    const f32 safe_sway_freq = std::isfinite(sway_freq) ? sway_freq : 0.0F;

    usize write = 0U;
    for (usize read = 0U; read < count_; ++read) {
        SmokePuff2D puff = items_[read];
        puff.age += dt;
        if (puff.age < puff.max_life) {
            const f32 sway = std::cos(puff.age * safe_sway_freq + puff.sway_phase) * puff.sway_amp;
            puff.pos.x += (puff.vel.x + sway) * dt;
            puff.pos.y += puff.vel.y * dt;
            if (apply_drag) {
                puff.vel.x *= damp;
            }
            items_[write++] = puff;
        }
    }
    items_.resize(write);
    count_ = write;
}

u32 SmokePuffBuffer2D::stage_index(const SmokePuff2D& puff, u32 stage_count) noexcept {
    if (stage_count <= 1U) {
        return 0U;
    }
    const f32 age = std::isfinite(puff.age) ? std::max(0.0F, puff.age) : 0.0F;
    if (!std::isfinite(puff.max_life) || puff.max_life <= 1.0e-6F) {
        return (age > 0.0F) ? (stage_count - 1U) : 0U;
    }
    const f32 t = std::clamp(age / puff.max_life, 0.0F, 1.0F);
    const u32 idx = static_cast<u32>(std::floor(t * static_cast<f32>(stage_count)));
    return std::min(idx, stage_count - 1U);
}

void SmokePuffBuffer2D::render(Renderer& renderer, Vec2 world_origin, Vec2 canvas_size,
                               TextureHandle atlas_tex, Vec2 strip_origin_px, u32 cell_size,
                               u32 stage_count, f32 pixels_per_unit,
                               u32 palette_row_count) const {
    if (count_ == 0U || canvas_size.x <= 0.0F || canvas_size.y <= 0.0F ||
        !std::isfinite(world_origin.x) || !std::isfinite(world_origin.y) ||
        !std::isfinite(canvas_size.x) || !std::isfinite(canvas_size.y)) {
        return;
    }
    const f32 ppu =
        (std::isfinite(pixels_per_unit) && pixels_per_unit > 0.0F) ? pixels_per_unit : 1.0F;
    const u32 safe_cell = std::max<u32>(1U, cell_size);
    const f32 cell_f = static_cast<f32>(safe_cell);
    const u32 safe_stages = std::max<u32>(1U, stage_count);
    const f32 raw_draw_sz = cell_f * ppu;
    const f32 draw_sz =
        std::isfinite(raw_draw_sz) ? std::clamp(std::round(raw_draw_sz), 1.0F, 16384.0F) : 1.0F;
    const f32 half_sz = std::round(draw_sz * 0.5F);
    const bool valid_origin = std::isfinite(strip_origin_px.x) && std::isfinite(strip_origin_px.y);

    const usize cap = items_.size();
    for (usize i = 0U; i < count_; ++i) {
        const SmokePuff2D& puff = items_[(head_ + i) % cap];
        const Vec2 c = components::snap_to_canvas_grid(puff.pos * ppu, world_origin);
        const RectF dst{c.x - half_sz, c.y - half_sz, draw_sz, draw_sz};
        if (!components::is_visible_on_canvas({dst.x, dst.y}, {dst.w, dst.h}, canvas_size, 4.0F)) {
            continue;
        }
        const u32 st = stage_index(puff, safe_stages);
        if (atlas_tex.valid() && valid_origin) {
            const u32 row = (palette_row_count > 0U)
                                ? std::min<u32>(static_cast<u32>(puff.palette_row),
                                                palette_row_count - 1U)
                                : static_cast<u32>(puff.palette_row);
            const RectF src{
                strip_origin_px.x + static_cast<f32>(st) * cell_f,
                strip_origin_px.y + static_cast<f32>(row) * cell_f,
                cell_f,
                cell_f,
            };
            const FlipMode flip = puff.flip_x ? FlipMode::Horizontal : FlipMode::None;
            renderer.draw_texture(atlas_tex, src, dst, flip);
            continue;
        }

        // Single-primitive headless / no-atlas fallback (zero per-pixel draw_point loops).
        const f32 age = std::isfinite(puff.age) ? std::max(0.0F, puff.age) : 0.0F;
        const f32 t = (std::isfinite(puff.max_life) && puff.max_life > 1.0e-6F)
                          ? std::clamp(age / puff.max_life, 0.0F, 1.0F)
                          : (age > 0.0F ? 1.0F : 0.0F);
        const Color col = (st == 0U) ? puff.fallback_dark
                                     : ((st == 1U) ? puff.fallback_mid : puff.fallback_light);
        const f32 raw_r = puff.radius * ppu * (0.78F + 0.40F * t);
        const f32 clamped_r = std::isfinite(raw_r) ? std::clamp(raw_r, 1.0F, 16384.0F) : 1.0F;
        const i32 r = std::max<i32>(1, static_cast<i32>(std::round(clamped_r)));
        if (st * 2U < safe_stages) {
            renderer.draw_circle_filled(c, r, col);
        } else {
            renderer.draw_circle_outline(c, r, col);
        }
    }
}

const SmokePuff2D& SmokePuffBuffer2D::at_oldest(usize index) const noexcept {
    WOPE_ASSERT(index < count_, "SmokePuffBuffer2D::at_oldest index out of range");
    return items_[(head_ + index) % items_.size()];
}

}  // namespace wope::fx
