#include "wope/renderer/effects3d.hpp"

#include <algorithm>
#include <cmath>

namespace wope::fx {

ParticleBuffer3D::ParticleBuffer3D(usize max_count, u64 rng_seed)
    : capacity_(max_count), rng_(rng_seed) {
    if (capacity_ > 0U) {
        particles_.reserve(capacity_);
    }
}

void ParticleBuffer3D::set_capacity(usize max_count) {
    capacity_ = max_count;
    overwrite_idx_ = 0U;
    if (capacity_ == 0U) {
        particles_.clear();
        return;
    }
    if (particles_.size() > capacity_) {
        particles_.resize(capacity_);
    }
    particles_.reserve(capacity_);
}

void ParticleBuffer3D::clear() noexcept {
    particles_.clear();
    overwrite_idx_ = 0U;
}

void ParticleBuffer3D::emit(const Particle3D& particle) {
    const auto finite_v3 = [](Vec3 v) noexcept {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    if (capacity_ == 0U || !finite_v3(particle.pos) || !finite_v3(particle.vel) ||
        !finite_v3(particle.rot) || !finite_v3(particle.spin) ||
        !std::isfinite(particle.life) || !std::isfinite(particle.max_life) ||
        !std::isfinite(particle.size) || !std::isfinite(particle.gravity) ||
        particle.life < 0.0F || particle.max_life <= 0.0F || particle.life >= particle.max_life ||
        particle.size <= 0.0F) {
        return;
    }
    if (particles_.size() < capacity_) {
        particles_.push_back(particle);
    } else {
        particles_[overwrite_idx_ % particles_.size()] = particle;
        overwrite_idx_ = (overwrite_idx_ + 1U) % capacity_;
    }
}

void ParticleBuffer3D::emit_burst(const ParticleBurstParams3D& params) {
    if (capacity_ == 0U || params.count == 0U || !std::isfinite(params.origin.x) ||
        !std::isfinite(params.origin.y) || !std::isfinite(params.origin.z)) {
        return;
    }
    const f32 lo_life = std::max(0.02F, std::isfinite(params.min_life) ? params.min_life : 0.35F);
    const f32 hi_life =
        std::max(lo_life, std::isfinite(params.max_life) ? params.max_life : lo_life);
    const f32 speed = std::isfinite(params.speed) ? std::max(0.0F, params.speed) : 4.5F;
    const f32 size = std::isfinite(params.size) ? std::max(0.01F, params.size) : 0.2F;
    const f32 grav = std::isfinite(params.gravity) ? params.gravity : 16.0F;
    const f32 sxz = std::isfinite(params.spread_xz) ? std::max(0.0F, params.spread_xz) : 0.45F;
    const f32 sy = std::isfinite(params.spread_y) ? std::max(0.0F, params.spread_y) : 0.35F;

    for (u32 i = 0U; i < params.count; ++i) {
        const f32 angle = rng_.next_unit_f32() * kTwoPi;
        const f32 hspeed = speed * (0.35F + 0.65F * rng_.next_unit_f32());
        const f32 vy = speed * (0.65F + 0.75F * rng_.next_unit_f32());
        const Particle3D item{
            .pos = params.origin + Vec3{(rng_.next_unit_f32() - 0.5F) * sxz,
                                        rng_.next_unit_f32() * sy,
                                        (rng_.next_unit_f32() - 0.5F) * sxz},
            .vel = {std::cos(angle) * hspeed, vy, std::sin(angle) * hspeed},
            .rot = {rng_.next_unit_f32() * kTwoPi, rng_.next_unit_f32() * kTwoPi,
                    rng_.next_unit_f32() * kTwoPi},
            .spin = {(rng_.next_unit_f32() - 0.5F) * 12.0F,
                     (rng_.next_unit_f32() - 0.5F) * 12.0F,
                     (rng_.next_unit_f32() - 0.5F) * 12.0F},
            .color = (i % 2U == 0U) ? params.color_a : params.color_b,
            .size = size * (0.75F + 0.55F * rng_.next_unit_f32()),
            .life = 0.0F,
            .max_life = lo_life + (hi_life - lo_life) * rng_.next_unit_f32(),
            .gravity = grav,
            .unlit = params.unlit,
        };
        emit(item);
    }
}

void ParticleBuffer3D::update(f32 dt, f32 floor_y, f32 bounce_restitution,
                              f32 ground_friction) noexcept {
    if (!std::isfinite(dt) || dt <= 0.0F) {
        return;
    }
    const f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
    const f32 safe_floor = std::isfinite(floor_y) ? floor_y : 0.0F;
    const f32 restitution =
        std::isfinite(bounce_restitution) ? std::clamp(bounce_restitution, 0.0F, 1.0F) : 0.35F;
    const f32 friction =
        std::isfinite(ground_friction) ? std::clamp(ground_friction, 0.0F, 1.0F) : 0.65F;

    for (usize i = 0U; i < particles_.size();) {
        auto& p = particles_[i];
        p.life += safe_dt;
        if (p.life >= p.max_life) {
            particles_[i] = particles_.back();
            particles_.pop_back();
            continue;
        }
        p.vel.y -= p.gravity * safe_dt;
        p.pos += p.vel * safe_dt;
        p.rot += p.spin * safe_dt;
        const f32 min_y = safe_floor + p.size * 0.5F;
        if (p.pos.y < min_y) {
            p.pos.y = min_y;
            p.vel.y = -p.vel.y * restitution;
            p.vel.x *= friction;
            p.vel.z *= friction;
        }
        ++i;
    }
}

void ParticleBuffer3D::render(Rasterizer3D& rasterizer, const Mesh3D& unit_mesh,
                              f32 dither_start_ratio, u8 dither_level) const {
    if (unit_mesh.empty() || particles_.empty()) {
        return;
    }
    const f32 dither_thresh =
        std::isfinite(dither_start_ratio) ? std::clamp(dither_start_ratio, 0.0F, 1.0F) : 0.72F;
    for (const auto& p : particles_) {
        const f32 life_t = std::clamp(p.life / std::max(0.01F, p.max_life), 0.0F, 1.0F);
        const f32 sc = p.size * (1.0F - 0.55F * life_t);
        const Mat4 pm = mat4_translation(p.pos) * mat4_rotation_y(p.rot.y) *
                        mat4_rotation_x(p.rot.x) * mat4_rotation_z(p.rot.z) *
                        mat4_scale({sc, sc, sc});
        rasterizer.draw_mesh(unit_mesh, DrawParams3D{
                                            .model = pm,
                                            .tint = p.color,
                                            .unlit = p.unlit,
                                            .dither_stipple = (life_t > dither_thresh),
                                            .dither_level = dither_level,
                                        });
    }
}

void ParticleBuffer3D::ensure_unit_cube() {
    if (!unit_cube_.empty()) {
        return;
    }
    unit_cube_.append_box({0.0F, 0.0F, 0.0F}, {0.5F, 0.5F, 0.5F}, Color{255U, 255U, 255U, 255U});
}

void ParticleBuffer3D::render(Rasterizer3D& rasterizer, f32 dither_start_ratio,
                              u8 dither_level) {
    if (particles_.empty()) {
        return;
    }
    ensure_unit_cube();
    render(rasterizer, unit_cube_, dither_start_ratio, dither_level);
}

}  // namespace wope::fx
