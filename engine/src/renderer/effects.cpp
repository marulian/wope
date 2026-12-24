#include "wope/renderer/effects.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "wope/core/assert.hpp"
#include "wope/ecs/components/camera.hpp"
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
