#include "wope/renderer/effects3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace wope::fx {

namespace {

[[nodiscard]] inline bool finite_v3(Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] inline f32 mesh_bounding_radius(const Mesh3D& mesh) noexcept {
    f32 max_r_sq = 0.0F;
    for (const auto& v : mesh.vertices) {
        const f32 r_sq = length_sq(v.position);
        if (std::isfinite(r_sq) && r_sq > max_r_sq) {
            max_r_sq = r_sq;
        }
    }
    return std::sqrt(max_r_sq);
}

struct CameraCullContext {
    Vec3 eye{0.0F, 0.0F, 0.0F};
    Vec3 forward{0.0F, 0.0F, -1.0F};
    f32 far_z{160.0F};
    f32 tan_diag{1.0F};
    f32 inv_cos{1.41421356F};
    bool valid{false};

    [[nodiscard]] static CameraCullContext from_rasterizer(const Rasterizer3D& rasterizer) noexcept {
        CameraCullContext ctx{};
        const Camera3D& cam = rasterizer.camera();
        if (rasterizer.width() == 0U || rasterizer.height() == 0U || !finite_v3(cam.eye) ||
            !finite_v3(cam.target) || !std::isfinite(cam.fov_y_rad) || !std::isfinite(cam.near_z) ||
            !std::isfinite(cam.far_z)) {
            return ctx;
        }
        Vec3 f = normalized(cam.target - cam.eye);
        if (length_sq(f) <= 1.0e-8F) {
            f = Vec3{0.0F, 0.0F, -1.0F};
        }
        const f32 aspect =
            static_cast<f32>(rasterizer.width()) / static_cast<f32>(rasterizer.height());
        const f32 safe_aspect = aspect > 1.0e-5F ? aspect : 1.0F;
        const f32 safe_near = cam.near_z > 1.0e-5F ? cam.near_z : 0.1F;
        const f32 safe_far = cam.far_z > safe_near + 1.0e-4F ? cam.far_z : (safe_near + 100.0F);
        const f32 tan_y = std::tan(std::clamp(cam.fov_y_rad, 0.05F, kPi - 0.05F) * 0.5F);
        const f32 tan_x = tan_y * safe_aspect;
        const f32 tan_diag_sq = tan_x * tan_x + tan_y * tan_y;
        ctx.eye = cam.eye;
        ctx.forward = f;
        ctx.far_z = safe_far;
        ctx.tan_diag = std::sqrt(tan_diag_sq);
        ctx.inv_cos = std::sqrt(1.0F + tan_diag_sq);
        ctx.valid = std::isfinite(ctx.tan_diag) && std::isfinite(ctx.inv_cos);
        return ctx;
    }

    /// Returns true only when the sphere `(center, radius)` is provably strictly outside the
    /// camera's `[0, far_z]` depth range or circumscribing view cone (never culls visible geometry).
    [[nodiscard]] bool is_culled(Vec3 center, f32 radius) const noexcept {
        if (!valid || !std::isfinite(radius) || radius < 0.0F) {
            return false;
        }
        const Vec3 rel = center - eye;
        const f32 fwd = dot(rel, forward);
        if (fwd < -radius || fwd > far_z + radius) {
            return true;
        }
        const f32 perp_sq = std::max(0.0F, length_sq(rel) - fwd * fwd);
        if (!std::isfinite(perp_sq)) {
            return false;
        }
        const f32 max_perp = std::max(0.0F, fwd) * tan_diag + radius * inv_cos;
        return perp_sq > max_perp * max_perp;
    }
};

}  // namespace

// --- ParticleBuffer3D ---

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
    if (capacity_ == 0U || !finite_v3(particle.pos) || !finite_v3(particle.vel) ||
        !finite_v3(particle.rot) || !finite_v3(particle.spin) ||
        !std::isfinite(particle.life) || !std::isfinite(particle.max_life) ||
        !std::isfinite(particle.size) || !std::isfinite(particle.gravity) ||
        particle.life < 0.0F || particle.max_life <= 0.0F || particle.life >= particle.max_life ||
        particle.size <= 0.0F) {
        return;
    }
    Particle3D clean = particle;
    if (!std::isfinite(clean.end_size)) {
        clean.end_size = -1.0F;
    }
    if (!std::isfinite(clean.drag) || clean.drag < 0.0F) {
        clean.drag = 0.0F;
    }
    if (!std::isfinite(clean.emissive) || clean.emissive < 0.0F) {
        clean.emissive = 0.0F;
    }
    clean.color.a = 255U;
    if (clean.lerp_color) {
        clean.end_color.a = 255U;
    }

    if (particles_.size() < capacity_) {
        particles_.push_back(clean);
    } else {
        particles_[overwrite_idx_ % particles_.size()] = clean;
        overwrite_idx_ = (overwrite_idx_ + 1U) % capacity_;
    }
}

void ParticleBuffer3D::emit_burst(const ParticleBurstParams3D& params) {
    if (capacity_ == 0U || params.count == 0U || !finite_v3(params.origin)) {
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

void ParticleBuffer3D::emit_smoke_plume(const SmokePlumeParams3D& params) {
    if (capacity_ == 0U || params.count == 0U || !finite_v3(params.origin)) {
        return;
    }
    const f32 lo_life = std::max(0.05F, std::isfinite(params.min_life) ? params.min_life : 0.75F);
    const f32 hi_life =
        std::max(lo_life, std::isfinite(params.max_life) ? params.max_life : lo_life);
    const f32 rise = std::isfinite(params.rise_speed) ? params.rise_speed : 2.4F;
    const f32 hspd = std::isfinite(params.horizontal_speed) ? std::max(0.0F, params.horizontal_speed)
                                                            : 0.9F;
    const f32 s0 = std::isfinite(params.start_size) ? std::max(0.02F, params.start_size) : 0.28F;
    const f32 s1 = std::isfinite(params.end_size) ? std::max(0.02F, params.end_size) : 0.85F;
    const f32 sxz = std::isfinite(params.spread_xz) ? std::max(0.0F, params.spread_xz) : 0.35F;
    const f32 sy = std::isfinite(params.spread_y) ? std::max(0.0F, params.spread_y) : 0.18F;
    const f32 buoy = std::isfinite(params.buoyancy) ? params.buoyancy : 1.2F;
    const f32 drag = (std::isfinite(params.drag) && params.drag > 0.0F) ? params.drag : 0.0F;
    const f32 emissive =
        (std::isfinite(params.emissive) && params.emissive > 0.0F) ? params.emissive : 0.0F;

    for (u32 i = 0U; i < params.count; ++i) {
        const f32 angle = rng_.next_unit_f32() * kTwoPi;
        const f32 rspd = hspd * (0.35F + 0.65F * rng_.next_unit_f32());
        const f32 vy = rise * (0.75F + 0.50F * rng_.next_unit_f32());
        const f32 size_var = 0.82F + 0.38F * rng_.next_unit_f32();
        const Particle3D item{
            .pos = params.origin + Vec3{(rng_.next_unit_f32() - 0.5F) * sxz,
                                        rng_.next_unit_f32() * sy,
                                        (rng_.next_unit_f32() - 0.5F) * sxz},
            .vel = {std::cos(angle) * rspd, vy, std::sin(angle) * rspd},
            .rot = {rng_.next_unit_f32() * kTwoPi, rng_.next_unit_f32() * kTwoPi,
                    rng_.next_unit_f32() * kTwoPi},
            .spin = {(rng_.next_unit_f32() - 0.5F) * 2.4F,
                     (rng_.next_unit_f32() - 0.5F) * 2.4F,
                     (rng_.next_unit_f32() - 0.5F) * 2.4F},
            .color = params.start_color,
            .size = s0 * size_var,
            .life = 0.0F,
            .max_life = lo_life + (hi_life - lo_life) * rng_.next_unit_f32(),
            .gravity = -buoy,
            .unlit = false,
            .end_size = s1 * size_var,
            .end_color = params.end_color,
            .lerp_color = true,
            .drag = drag,
            .progressive_dither = true,
            .emissive = emissive,
            .mesh_kind = particle_mesh::kPuff,
        };
        emit(item);
    }
}

void ParticleBuffer3D::emit_sparks(const SparkBurstParams3D& params) {
    if (capacity_ == 0U || params.count == 0U || !finite_v3(params.origin)) {
        return;
    }
    const f32 lo_life = std::max(0.02F, std::isfinite(params.min_life) ? params.min_life : 0.18F);
    const f32 hi_life =
        std::max(lo_life, std::isfinite(params.max_life) ? params.max_life : lo_life);
    const f32 min_spd = std::isfinite(params.min_speed) ? std::max(0.0F, params.min_speed) : 5.0F;
    const f32 max_spd =
        std::max(min_spd, std::isfinite(params.max_speed) ? params.max_speed : min_spd);
    const f32 s0 = std::isfinite(params.size) ? std::max(0.01F, params.size) : 0.14F;
    const f32 s1 = std::isfinite(params.end_size) ? std::max(0.01F, params.end_size) : 0.04F;
    const f32 grav = std::isfinite(params.gravity) ? params.gravity : 22.0F;
    const f32 drag = (std::isfinite(params.drag) && params.drag > 0.0F) ? params.drag : 0.0F;
    const f32 sxz = std::isfinite(params.spread_xz) ? std::max(0.0F, params.spread_xz) : 0.20F;
    const f32 sy = std::isfinite(params.spread_y) ? std::max(0.0F, params.spread_y) : 0.15F;
    const f32 emissive =
        (std::isfinite(params.emissive) && params.emissive > 0.0F) ? params.emissive : 0.0F;
    const Vec3 bias = finite_v3(params.bias_dir) ? params.bias_dir : Vec3{0.0F, 0.4F, 0.0F};

    for (u32 i = 0U; i < params.count; ++i) {
        const f32 angle = rng_.next_unit_f32() * kTwoPi;
        const f32 elev = 0.25F + 0.75F * rng_.next_unit_f32();
        const Vec3 rand_dir = normalized(
            Vec3{std::cos(angle) * (1.0F - elev * 0.35F), elev,
                 std::sin(angle) * (1.0F - elev * 0.35F)} +
            bias);
        const f32 spd = min_spd + (max_spd - min_spd) * rng_.next_unit_f32();
        const Particle3D item{
            .pos = params.origin + Vec3{(rng_.next_unit_f32() - 0.5F) * sxz,
                                        rng_.next_unit_f32() * sy,
                                        (rng_.next_unit_f32() - 0.5F) * sxz},
            .vel = rand_dir * spd,
            .rot = {rng_.next_unit_f32() * kTwoPi, rng_.next_unit_f32() * kTwoPi,
                    rng_.next_unit_f32() * kTwoPi},
            .spin = {(rng_.next_unit_f32() - 0.5F) * 18.0F,
                     (rng_.next_unit_f32() - 0.5F) * 18.0F,
                     (rng_.next_unit_f32() - 0.5F) * 18.0F},
            .color = params.start_color,
            .size = s0 * (0.75F + 0.5F * rng_.next_unit_f32()),
            .life = 0.0F,
            .max_life = lo_life + (hi_life - lo_life) * rng_.next_unit_f32(),
            .gravity = grav,
            .unlit = false,
            .end_size = s1,
            .end_color = params.end_color,
            .lerp_color = true,
            .drag = drag,
            .progressive_dither = true,
            .emissive = emissive,
            .mesh_kind = particle_mesh::kShard,
        };
        emit(item);
    }
}

void ParticleBuffer3D::emit_destruction_burst(const DestructionBurstParams3D& params) {
    if (capacity_ == 0U || !finite_v3(params.origin)) {
        return;
    }
    const f32 sc = (std::isfinite(params.scale) && params.scale > 0.05F) ? params.scale : 1.0F;
    const Vec3 impact = finite_v3(params.impact_dir) ? params.impact_dir : Vec3{0.0F, 0.0F, 0.0F};

    // 1. Brief bright core flash puffs.
    for (u32 i = 0U; i < 2U; ++i) {
        emit(Particle3D{
            .pos = params.origin + Vec3{0.0F, 0.15F * sc, 0.0F},
            .vel = {0.0F, (0.6F + 0.4F * static_cast<f32>(i)) * sc, 0.0F},
            .rot = {rng_.next_unit_f32() * kTwoPi, rng_.next_unit_f32() * kTwoPi, 0.0F},
            .spin = {2.0F, 3.0F, 2.0F},
            .color = params.flash_color,
            .size = 0.45F * sc,
            .life = 0.0F,
            .max_life = 0.16F + 0.06F * static_cast<f32>(i),
            .gravity = -0.5F,
            .unlit = false,
            .end_size = 1.05F * sc,
            .end_color = params.smoke_start_color,
            .lerp_color = true,
            .drag = 3.0F,
            .progressive_dither = true,
            .emissive = 1.2F,
            .mesh_kind = particle_mesh::kPuff,
        });
    }

    // 2. Tumbling debris chunks biased by impact direction.
    for (u32 i = 0U; i < params.debris_count; ++i) {
        const f32 angle = rng_.next_unit_f32() * kTwoPi;
        const f32 hspeed = (2.8F + 4.2F * rng_.next_unit_f32()) * sc;
        const f32 vy = (3.8F + 4.4F * rng_.next_unit_f32()) * sc;
        emit(Particle3D{
            .pos = params.origin + Vec3{(rng_.next_unit_f32() - 0.5F) * 0.55F * sc,
                                        rng_.next_unit_f32() * 0.45F * sc,
                                        (rng_.next_unit_f32() - 0.5F) * 0.55F * sc},
            .vel = Vec3{std::cos(angle) * hspeed, vy, std::sin(angle) * hspeed} + impact * (2.5F * sc),
            .rot = {rng_.next_unit_f32() * kTwoPi, rng_.next_unit_f32() * kTwoPi,
                    rng_.next_unit_f32() * kTwoPi},
            .spin = {(rng_.next_unit_f32() - 0.5F) * 14.0F,
                     (rng_.next_unit_f32() - 0.5F) * 14.0F,
                     (rng_.next_unit_f32() - 0.5F) * 14.0F},
            .color = ((i & 1U) == 0U) ? params.debris_color_a : params.debris_color_b,
            .size = (0.18F + 0.16F * rng_.next_unit_f32()) * sc,
            .life = 0.0F,
            .max_life = 0.55F + 0.45F * rng_.next_unit_f32(),
            .gravity = 18.0F,
            .unlit = false,
            .end_size = 0.08F * sc,
            .drag = 0.35F,
            .progressive_dither = false,
            .emissive = 0.0F,
            .mesh_kind = ((i % 3U) == 0U) ? particle_mesh::kShard : particle_mesh::kCube,
        });
    }

    // 3. Rising smoke puffs with warm-to-charcoal color ramp.
    if (params.smoke_count > 0U) {
        emit_smoke_plume(SmokePlumeParams3D{
            .origin = params.origin + Vec3{0.0F, 0.12F * sc, 0.0F},
            .start_color = params.smoke_start_color,
            .end_color = params.smoke_end_color,
            .count = params.smoke_count,
            .rise_speed = 2.2F * sc,
            .horizontal_speed = 1.25F * sc,
            .start_size = 0.32F * sc,
            .end_size = 1.05F * sc,
            .min_life = 0.70F,
            .max_life = 1.35F,
            .spread_xz = 0.50F * sc,
            .spread_y = 0.28F * sc,
            .buoyancy = 1.4F,
            .drag = 1.8F,
            .emissive = 0.25F,
        });
    }

    // 4. High-velocity bouncing sparks.
    if (params.spark_count > 0U) {
        emit_sparks(SparkBurstParams3D{
            .origin = params.origin + Vec3{0.0F, 0.18F * sc, 0.0F},
            .bias_dir = impact * 0.65F + Vec3{0.0F, 0.55F, 0.0F},
            .start_color = params.flash_color,
            .end_color = Color{255U, 108U, 24U, 255U},
            .count = params.spark_count,
            .min_speed = 4.5F * sc,
            .max_speed = 10.0F * sc,
            .size = 0.14F * sc,
            .end_size = 0.04F * sc,
            .min_life = 0.20F,
            .max_life = 0.45F,
            .gravity = 22.0F,
            .drag = 1.1F,
            .spread_xz = 0.30F * sc,
            .spread_y = 0.20F * sc,
            .emissive = 1.1F,
        });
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
        if (p.drag > 0.0F) {
            const f32 damp = std::exp(-p.drag * safe_dt);
            p.vel *= damp;
        }
        p.pos += p.vel * safe_dt;
        p.rot += p.spin * safe_dt;
        const f32 life_t = std::clamp(p.life / std::max(0.01F, p.max_life), 0.0F, 1.0F);
        const f32 cur_size =
            (p.end_size >= 0.0F) ? (p.size + (p.end_size - p.size) * life_t) : p.size;
        const f32 min_y = safe_floor + std::max(0.01F, cur_size) * 0.5F;
        if (p.pos.y < min_y) {
            p.pos.y = min_y;
            if (p.vel.y < 0.0F) {
                p.vel.y = -p.vel.y * restitution;
            }
            p.vel.x *= friction;
            p.vel.z *= friction;
        }
        ++i;
    }
}

void ParticleBuffer3D::render_styled(Rasterizer3D& rasterizer, const Mesh3D& cube_mesh,
                                     const Mesh3D* puff_mesh, const Mesh3D* shard_mesh,
                                     f32 dither_start_ratio, u8 dither_level) const {
    if (cube_mesh.empty() || particles_.empty()) {
        return;
    }
    const f32 dither_thresh =
        std::isfinite(dither_start_ratio) ? std::clamp(dither_start_ratio, 0.0F, 1.0F) : 0.72F;
    const Mesh3D& resolved_puff =
        (puff_mesh != nullptr && !puff_mesh->empty()) ? *puff_mesh : cube_mesh;
    const Mesh3D& resolved_shard =
        (shard_mesh != nullptr && !shard_mesh->empty()) ? *shard_mesh : cube_mesh;

    const CameraCullContext cull = CameraCullContext::from_rasterizer(rasterizer);
    const f32 cube_radius = cull.valid ? mesh_bounding_radius(cube_mesh) : 0.0F;
    const f32 puff_radius =
        cull.valid ? ((&resolved_puff == &cube_mesh) ? cube_radius : mesh_bounding_radius(resolved_puff))
                   : 0.0F;
    const f32 shard_radius =
        cull.valid ? ((&resolved_shard == &cube_mesh) ? cube_radius : mesh_bounding_radius(resolved_shard))
                   : 0.0F;

    for (const auto& p : particles_) {
        const f32 life_t = std::clamp(p.life / std::max(0.01F, p.max_life), 0.0F, 1.0F);
        const f32 sc = (p.end_size >= 0.0F) ? (p.size + (p.end_size - p.size) * life_t)
                                            : (p.size * (1.0F - 0.55F * life_t));
        if (sc <= 1.0e-4F) {
            continue;
        }

        const Mesh3D* target_mesh = &cube_mesh;
        f32 target_radius = cube_radius;
        if (p.mesh_kind == particle_mesh::kPuff) {
            target_mesh = &resolved_puff;
            target_radius = puff_radius;
        } else if (p.mesh_kind == particle_mesh::kShard) {
            target_mesh = &resolved_shard;
            target_radius = shard_radius;
        }
        if (cull.is_culled(p.pos, sc * target_radius + 0.25F)) {
            continue;
        }

        bool use_stipple = false;
        u8 stipple_lvl = dither_level;
        if (p.progressive_dither) {
            const u8 lvl = compute_bayer_fade_level(life_t, 0.0F, 16U, 0U);
            if (lvl == 0U) {
                continue;
            }
            use_stipple = (lvl < 16U);
            stipple_lvl = lvl;
        } else {
            use_stipple = (life_t > dither_thresh);
        }

        const Color tint = p.lerp_color ? lerp_color_rgb(p.color, p.end_color, life_t) : p.color;
        const Mat4 pm = mat4_translation(p.pos) * mat4_rotation_y(p.rot.y) *
                        mat4_rotation_x(p.rot.x) * mat4_rotation_z(p.rot.z) *
                        mat4_scale({sc, sc, sc});

        rasterizer.draw_mesh(*target_mesh, DrawParams3D{
                                               .model = pm,
                                               .tint = tint,
                                               .unlit = p.unlit,
                                               .dither_stipple = use_stipple,
                                               .dither_level = stipple_lvl,
                                               .emissive = p.emissive,
                                           });
    }
}

void ParticleBuffer3D::render(Rasterizer3D& rasterizer, const Mesh3D& unit_mesh,
                              f32 dither_start_ratio, u8 dither_level) const {
    render_styled(rasterizer, unit_mesh, nullptr, nullptr, dither_start_ratio, dither_level);
}

void ParticleBuffer3D::render(Rasterizer3D& rasterizer, const Mesh3D& unit_mesh,
                              const Mesh3D* puff_mesh, f32 dither_start_ratio,
                              u8 dither_level) const {
    render_styled(rasterizer, unit_mesh, puff_mesh, nullptr, dither_start_ratio, dither_level);
}

void ParticleBuffer3D::ensure_builtin_meshes() {
    const Color white{255U, 255U, 255U, 255U};
    if (unit_cube_.empty()) {
        unit_cube_.append_box({0.0F, 0.0F, 0.0F}, {0.5F, 0.5F, 0.5F}, white);
    }
    if (unit_puff_.empty()) {
        unit_puff_.append_sphere({0.0F, 0.0F, 0.0F}, 0.52F, 3, 5, white);
    }
    if (unit_shard_.empty()) {
        unit_shard_.append_octahedron({0.0F, 0.0F, 0.0F}, {0.28F, 0.65F, 0.28F}, white);
    }
}

void ParticleBuffer3D::render(Rasterizer3D& rasterizer, f32 dither_start_ratio, u8 dither_level) {
    if (particles_.empty()) {
        return;
    }
    ensure_builtin_meshes();
    render_styled(rasterizer, unit_cube_, &unit_puff_, &unit_shard_, dither_start_ratio,
                  dither_level);
}

// --- ShockwaveBuffer3D ---

ShockwaveBuffer3D::ShockwaveBuffer3D(usize max_count) : capacity_(max_count) {
    if (capacity_ > 0U) {
        items_.reserve(capacity_);
    }
}

void ShockwaveBuffer3D::set_capacity(usize max_count) {
    capacity_ = max_count;
    overwrite_idx_ = 0U;
    if (capacity_ == 0U) {
        items_.clear();
        return;
    }
    if (items_.size() > capacity_) {
        items_.resize(capacity_);
    }
    items_.reserve(capacity_);
}

void ShockwaveBuffer3D::clear() noexcept {
    items_.clear();
    overwrite_idx_ = 0U;
}

void ShockwaveBuffer3D::emit(const Shockwave3D& wave) {
    if (capacity_ == 0U || !finite_v3(wave.center) || !std::isfinite(wave.start_radius) ||
        !std::isfinite(wave.end_radius) || !std::isfinite(wave.life) ||
        !std::isfinite(wave.max_life) || wave.life < 0.0F || wave.max_life <= 0.0F ||
        wave.life >= wave.max_life || wave.end_radius <= 0.0F) {
        return;
    }
    Shockwave3D clean = wave;
    clean.start_radius = std::max(0.01F, clean.start_radius);
    clean.end_radius = std::max(clean.start_radius, clean.end_radius);
    if (!std::isfinite(clean.emissive) || clean.emissive < 0.0F) {
        clean.emissive = 0.0F;
    }
    clean.color.a = 255U;
    clean.end_color.a = 255U;

    if (items_.size() < capacity_) {
        items_.push_back(clean);
    } else {
        items_[overwrite_idx_ % items_.size()] = clean;
        overwrite_idx_ = (overwrite_idx_ + 1U) % capacity_;
    }
}

void ShockwaveBuffer3D::update(f32 dt) noexcept {
    if (!std::isfinite(dt) || dt <= 0.0F) {
        return;
    }
    const f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
    for (usize i = 0U; i < items_.size();) {
        auto& w = items_[i];
        w.life += safe_dt;
        if (w.life >= w.max_life) {
            items_[i] = items_.back();
            items_.pop_back();
            continue;
        }
        ++i;
    }
}

void ShockwaveBuffer3D::ensure_unit_ring() {
    if (!unit_ring_.empty()) {
        return;
    }
    unit_ring_.append_ring_xz({0.0F, 0.0F, 0.0F}, 0.72F, 1.0F, 18, Color{255U, 255U, 255U, 255U});
}

void ShockwaveBuffer3D::render(Rasterizer3D& rasterizer, const Mesh3D& ring_mesh,
                               f32 depth_bias) const {
    if (ring_mesh.empty() || items_.empty()) {
        return;
    }
    const f32 safe_bias = std::isfinite(depth_bias) ? depth_bias : -0.0006F;
    const CameraCullContext cull = CameraCullContext::from_rasterizer(rasterizer);
    const f32 ring_radius = cull.valid ? mesh_bounding_radius(ring_mesh) : 0.0F;
    for (const auto& w : items_) {
        const f32 t = std::clamp(w.life / std::max(0.01F, w.max_life), 0.0F, 1.0F);
        const u8 lvl = compute_bayer_fade_level(t, 0.0F, 16U, 0U);
        if (lvl == 0U) {
            continue;
        }
        const f32 ease_t = 1.0F - (1.0F - t) * (1.0F - t);
        const f32 radius = w.start_radius + (w.end_radius - w.start_radius) * ease_t;
        if (cull.is_culled(w.center, ring_radius * std::max(radius, 1.0F) + 0.25F)) {
            continue;
        }
        const Color col = w.lerp_color ? lerp_color_rgb(w.color, w.end_color, t) : w.color;
        const Mat4 model = mat4_translation(w.center) * mat4_scale({radius, 1.0F, radius});
        rasterizer.draw_mesh(ring_mesh, DrawParams3D{
                                            .model = model,
                                            .tint = col,
                                            .depth_bias = safe_bias,
                                            .unlit = false,
                                            .double_sided = true,
                                            .dither_stipple = (lvl < 16U),
                                            .dither_level = lvl,
                                            .write_depth = false,
                                            .emissive = w.emissive,
                                        });
    }
}

void ShockwaveBuffer3D::render(Rasterizer3D& rasterizer, f32 depth_bias) {
    if (items_.empty()) {
        return;
    }
    ensure_unit_ring();
    render(rasterizer, unit_ring_, depth_bias);
}

// --- DecalBuffer3D ---

DecalBuffer3D::DecalBuffer3D(usize max_count) : capacity_(max_count) {
    if (capacity_ > 0U) {
        items_.reserve(capacity_);
    }
}

void DecalBuffer3D::set_capacity(usize max_count) {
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
    std::vector<Decal3D> ordered{};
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

void DecalBuffer3D::clear() noexcept {
    head_ = 0U;
    count_ = 0U;
    items_.clear();
}

void DecalBuffer3D::emit(const Decal3D& decal) {
    if (capacity_ == 0U || !finite_v3(decal.center) || !std::isfinite(decal.half_extents.x) ||
        !std::isfinite(decal.half_extents.y) || decal.half_extents.x <= 0.0F ||
        decal.half_extents.y <= 0.0F || !std::isfinite(decal.yaw_rad) ||
        !std::isfinite(decal.pitch_x_rad) || !std::isfinite(decal.roll_z_rad) ||
        !std::isfinite(decal.life) || !std::isfinite(decal.max_life) || decal.life < 0.0F) {
        return;
    }
    if (decal.max_life > 0.0F && decal.life >= decal.max_life) {
        return;
    }
    Decal3D clean = decal;
    clean.color.a = 255U;
    clean.base_dither_level = std::min<u8>(16U, clean.base_dither_level);
    clean.fade_start_ratio =
        std::isfinite(clean.fade_start_ratio) ? std::clamp(clean.fade_start_ratio, 0.0F, 0.99F)
                                              : 0.70F;

    if (items_.size() < capacity_) {
        items_.push_back(clean);
        count_ = items_.size();
        return;
    }
    items_[head_] = clean;
    head_ = (head_ + 1U) % capacity_;
}

void DecalBuffer3D::update(f32 dt) noexcept {
    if (count_ == 0U || !std::isfinite(dt) || dt <= 0.0F) {
        return;
    }
    const f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
    if (head_ != 0U) {
        std::rotate(items_.begin(), items_.begin() + static_cast<std::ptrdiff_t>(head_),
                    items_.end());
        head_ = 0U;
    }

    usize write = 0U;
    for (usize read = 0U; read < count_; ++read) {
        Decal3D d = items_[read];
        if (d.max_life > 0.0F) {
            d.life += safe_dt;
            if (d.life >= d.max_life) {
                continue;
            }
        }
        items_[write++] = d;
    }
    items_.resize(write);
    count_ = write;
}

void DecalBuffer3D::ensure_builtin_meshes() {
    const Color white{255U, 255U, 255U, 255U};
    if (quad_mesh_.empty()) {
        quad_mesh_.append_plane_xz({0.0F, 0.0F, 0.0F}, {1.0F, 1.0F}, white);
    }
    if (disc_mesh_.empty()) {
        constexpr i32 kSegs = 12;
        const f32 step = kTwoPi / static_cast<f32>(kSegs);
        const Vec3 up{0.0F, 1.0F, 0.0F};
        for (i32 i = 0; i < kSegs; ++i) {
            const f32 a0 = static_cast<f32>(i) * step;
            const f32 a1 = static_cast<f32>(i + 1) * step;
            const f32 c0 = std::cos(a0);
            const f32 s0 = std::sin(a0);
            const f32 c1 = std::cos(a1);
            const f32 s1 = std::sin(a1);
            // CCW viewed from +Y: center -> p1 -> p0.
            disc_mesh_.append_triangle({{0.0F, 0.0F, 0.0F}, up, {0.5F, 0.5F}, white},
                                       {{c1, 0.0F, s1}, up, {0.5F + c1 * 0.5F, 0.5F + s1 * 0.5F}, white},
                                       {{c0, 0.0F, s0}, up, {0.5F + c0 * 0.5F, 0.5F + s0 * 0.5F}, white});
        }
    }
    if (ring_mesh_.empty()) {
        ring_mesh_.append_ring_xz({0.0F, 0.0F, 0.0F}, 0.55F, 1.0F, 14, white);
    }
}

void DecalBuffer3D::render(Rasterizer3D& rasterizer, f32 depth_bias, f32 max_dist_xz) {
    if (count_ == 0U || items_.empty()) {
        return;
    }
    ensure_builtin_meshes();
    const f32 safe_bias = std::isfinite(depth_bias) ? depth_bias : -0.0004F;
    const CameraCullContext cull = CameraCullContext::from_rasterizer(rasterizer);
    const Vec3 cam_target = rasterizer.camera().target;
    const bool use_dist_cull =
        std::isfinite(max_dist_xz) && max_dist_xz > 0.0F && finite_v3(cam_target);
    const usize cap = items_.size();

    for (usize i = 0U; i < count_; ++i) {
        const Decal3D& d = items_[(head_ + i) % cap];
        const f32 bound_r = d.half_extents.x + d.half_extents.y + 0.25F;
        if (use_dist_cull) {
            const f32 dx = d.center.x - cam_target.x;
            const f32 dz = d.center.z - cam_target.z;
            const f32 effective_dist = max_dist_xz + bound_r;
            if (std::isfinite(effective_dist) && dx * dx + dz * dz > effective_dist * effective_dist) {
                continue;
            }
        }
        if (cull.is_culled(d.center, bound_r)) {
            continue;
        }
        u8 dither_lvl = d.base_dither_level;
        if (d.max_life > 0.0F) {
            const f32 life_t = std::clamp(d.life / d.max_life, 0.0F, 1.0F);
            dither_lvl = compute_bayer_fade_level(life_t, d.fade_start_ratio,
                                                  d.base_dither_level, 0U);
        }
        if (dither_lvl == 0U) {
            continue;
        }

        const Mesh3D* mesh = &disc_mesh_;
        if (d.shape == DecalShape3D::Quad) {
            mesh = &quad_mesh_;
        } else if (d.shape == DecalShape3D::Ring) {
            mesh = &ring_mesh_;
        }

        Mat4 model = mat4_translation(d.center) * mat4_rotation_y(d.yaw_rad);
        if (d.pitch_x_rad != 0.0F) {
            model = model * mat4_rotation_x(d.pitch_x_rad);
        }
        if (d.roll_z_rad != 0.0F) {
            model = model * mat4_rotation_z(d.roll_z_rad);
        }
        model = model * mat4_scale({d.half_extents.x, 1.0F, d.half_extents.y});

        rasterizer.draw_mesh(*mesh, DrawParams3D{
                                        .model = model,
                                        .tint = d.color,
                                        .depth_bias = safe_bias,
                                        .unlit = true,
                                        .double_sided = true,
                                        .dither_stipple = (dither_lvl < 16U),
                                        .dither_level = dither_lvl,
                                        .write_depth = false,
                                    });
    }
}

// --- SparkStreakBuffer3D ---

SparkStreakBuffer3D::SparkStreakBuffer3D(usize max_count, u64 rng_seed)
    : capacity_(max_count), rng_(rng_seed) {
    if (capacity_ > 0U) {
        items_.reserve(capacity_);
    }
}

void SparkStreakBuffer3D::set_capacity(usize max_count) {
    capacity_ = max_count;
    overwrite_idx_ = 0U;
    if (capacity_ == 0U) {
        items_.clear();
        return;
    }
    if (items_.size() > capacity_) {
        items_.resize(capacity_);
    }
    items_.reserve(capacity_);
}

void SparkStreakBuffer3D::clear() noexcept {
    items_.clear();
    overwrite_idx_ = 0U;
}

void SparkStreakBuffer3D::emit(const SparkStreak3D& streak) {
    if (capacity_ == 0U || !finite_v3(streak.pos) || !finite_v3(streak.vel) ||
        !std::isfinite(streak.length_scale) || !std::isfinite(streak.life) ||
        !std::isfinite(streak.max_life) || !std::isfinite(streak.gravity) ||
        streak.life < 0.0F || streak.max_life <= 0.0F || streak.life >= streak.max_life) {
        return;
    }
    SparkStreak3D clean = streak;
    clean.length_scale = std::clamp(clean.length_scale, 0.005F, 0.5F);
    if (!std::isfinite(clean.drag) || clean.drag < 0.0F) {
        clean.drag = 0.0F;
    }
    clean.color.a = 255U;
    clean.tail_color.a = 255U;

    if (items_.size() < capacity_) {
        items_.push_back(clean);
    } else {
        items_[overwrite_idx_ % items_.size()] = clean;
        overwrite_idx_ = (overwrite_idx_ + 1U) % capacity_;
    }
}

void SparkStreakBuffer3D::emit_burst(Vec3 origin, Vec3 bias_dir, u32 count, f32 speed, Color color,
                                     f32 max_life) {
    if (capacity_ == 0U || count == 0U || !finite_v3(origin)) {
        return;
    }
    const f32 safe_speed = (std::isfinite(speed) && speed > 0.0F) ? speed : 10.0F;
    const f32 safe_life = (std::isfinite(max_life) && max_life > 0.02F) ? max_life : 0.28F;
    const Vec3 safe_bias = finite_v3(bias_dir) ? bias_dir : Vec3{0.0F, 0.35F, 0.0F};

    for (u32 i = 0U; i < count; ++i) {
        const f32 ang = rng_.next_unit_f32() * kTwoPi;
        const f32 elev = 0.15F + 0.75F * rng_.next_unit_f32();
        const Vec3 dir = normalized(Vec3{std::cos(ang), elev, std::sin(ang)} + safe_bias);
        const f32 spd = safe_speed * (0.55F + 0.65F * rng_.next_unit_f32());
        emit(SparkStreak3D{
            .pos = origin,
            .vel = dir * spd,
            .color = color,
            .tail_color = Color{255U, 118U, 28U, 255U},
            .length_scale = 0.045F + 0.035F * rng_.next_unit_f32(),
            .life = 0.0F,
            .max_life = safe_life * (0.65F + 0.55F * rng_.next_unit_f32()),
            .gravity = 18.0F,
            .drag = 1.4F,
        });
    }
}

void SparkStreakBuffer3D::update(f32 dt, f32 floor_y, f32 bounce_restitution) noexcept {
    if (!std::isfinite(dt) || dt <= 0.0F) {
        return;
    }
    const f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
    const f32 safe_floor = std::isfinite(floor_y) ? floor_y : 0.0F;
    const f32 restitution =
        std::isfinite(bounce_restitution) ? std::clamp(bounce_restitution, 0.0F, 1.0F) : 0.45F;

    for (usize i = 0U; i < items_.size();) {
        auto& s = items_[i];
        s.life += safe_dt;
        if (s.life >= s.max_life) {
            items_[i] = items_.back();
            items_.pop_back();
            continue;
        }
        s.vel.y -= s.gravity * safe_dt;
        if (s.drag > 0.0F) {
            s.vel *= std::exp(-s.drag * safe_dt);
        }
        s.pos += s.vel * safe_dt;
        if (s.pos.y < safe_floor) {
            s.pos.y = safe_floor;
            if (s.vel.y < 0.0F) {
                s.vel.y = -s.vel.y * restitution;
            }
            s.vel.x *= 0.75F;
            s.vel.z *= 0.75F;
        }
        ++i;
    }
}

void SparkStreakBuffer3D::render(Rasterizer3D& rasterizer, f32 depth_bias) const {
    if (items_.empty()) {
        return;
    }
    const f32 safe_bias = std::isfinite(depth_bias) ? depth_bias : -0.002F;
    for (const auto& s : items_) {
        const f32 spd_sq = length_sq(s.vel);
        if (spd_sq <= 1.0e-5F) {
            continue;
        }
        const f32 life_t = std::clamp(s.life / std::max(0.01F, s.max_life), 0.0F, 1.0F);
        const Color col = lerp_color_rgb(s.color, s.tail_color, life_t);
        const Vec3 tail = s.pos - s.vel * s.length_scale;
        rasterizer.draw_line_3d(tail, s.pos, col, safe_bias, false);
    }
}

// --- TransientLightBuffer3D ---

TransientLightBuffer3D::TransientLightBuffer3D(usize max_count) : capacity_(max_count) {
    if (capacity_ > 0U) {
        items_.reserve(capacity_);
    }
}

void TransientLightBuffer3D::set_capacity(usize max_count) {
    capacity_ = max_count;
    overwrite_idx_ = 0U;
    if (capacity_ == 0U) {
        items_.clear();
        return;
    }
    if (items_.size() > capacity_) {
        items_.resize(capacity_);
    }
    items_.reserve(capacity_);
}

void TransientLightBuffer3D::clear() noexcept {
    items_.clear();
    overwrite_idx_ = 0U;
}

void TransientLightBuffer3D::emit(const TransientLight3D& light) {
    if (capacity_ == 0U || !finite_v3(light.position) || !std::isfinite(light.radius) ||
        !std::isfinite(light.intensity) || !std::isfinite(light.life) ||
        !std::isfinite(light.max_life) || light.radius <= 1.0e-4F || light.intensity <= 0.0F ||
        light.life < 0.0F || light.max_life <= 0.0F || light.life >= light.max_life) {
        return;
    }
    TransientLight3D clean = light;
    clean.color.a = 255U;

    if (items_.size() < capacity_) {
        items_.push_back(clean);
    } else {
        items_[overwrite_idx_ % items_.size()] = clean;
        overwrite_idx_ = (overwrite_idx_ + 1U) % capacity_;
    }
}

void TransientLightBuffer3D::update(f32 dt) noexcept {
    if (!std::isfinite(dt) || dt <= 0.0F) {
        return;
    }
    const f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
    for (usize i = 0U; i < items_.size();) {
        auto& tl = items_[i];
        tl.life += safe_dt;
        if (tl.life >= tl.max_life) {
            items_[i] = items_.back();
            items_.pop_back();
            continue;
        }
        ++i;
    }
}

void TransientLightBuffer3D::submit(Rasterizer3D& rasterizer, const Vec3* focus,
                                    f32 max_dist_xz) const noexcept {
    const usize existing = rasterizer.point_light_count();
    if (items_.empty() || existing >= Rasterizer3D::kMaxPointLights) {
        return;
    }
    const usize slots = Rasterizer3D::kMaxPointLights - existing;
    const bool has_focus = (focus != nullptr && finite_v3(*focus));

    if (!has_focus) {
        for (const auto& tl : items_) {
            if (rasterizer.point_light_count() >= Rasterizer3D::kMaxPointLights) {
                break;
            }
            const f32 remain = std::clamp(1.0F - tl.life / std::max(1.0e-4F, tl.max_life), 0.0F, 1.0F);
            if (remain <= 0.02F) {
                continue;
            }
            (void)rasterizer.add_point_light(PointLight3D{
                .position = tl.position,
                .color = tl.color,
                .radius = tl.radius,
                .intensity = tl.intensity * remain,
            });
        }
        return;
    }

    const bool use_dist_cull = std::isfinite(max_dist_xz) && max_dist_xz > 0.0F;
    const f32 max_dist_sq = use_dist_cull ? (max_dist_xz * max_dist_xz) : 0.0F;

    struct Candidate {
        usize index{0U};
        f32 eff_intensity{0.0F};
        f32 score{0.0F};
    };
    std::array<Candidate, Rasterizer3D::kMaxPointLights> top{};
    usize top_count = 0U;

    for (usize i = 0U; i < items_.size(); ++i) {
        const auto& tl = items_[i];
        const f32 remain = std::clamp(1.0F - tl.life / std::max(1.0e-4F, tl.max_life), 0.0F, 1.0F);
        if (remain <= 0.02F) {
            continue;
        }
        const f32 dx = tl.position.x - focus->x;
        const f32 dz = tl.position.z - focus->z;
        const f32 dist_sq = dx * dx + dz * dz;
        if (use_dist_cull && dist_sq > max_dist_sq) {
            continue;
        }
        const f32 eff_intensity = tl.intensity * remain;
        const f32 r_sq = std::max(1.0F, tl.radius * tl.radius);
        const f32 score = eff_intensity / (1.0F + dist_sq / r_sq);
        if (!std::isfinite(score)) {
            continue;
        }

        const Candidate cand{i, eff_intensity, score};
        if (top_count < slots) {
            usize pos = top_count;
            while (pos > 0U && cand.score > top[pos - 1U].score) {
                top[pos] = top[pos - 1U];
                --pos;
            }
            top[pos] = cand;
            ++top_count;
        } else if (cand.score > top[slots - 1U].score) {
            usize pos = slots - 1U;
            while (pos > 0U && cand.score > top[pos - 1U].score) {
                top[pos] = top[pos - 1U];
                --pos;
            }
            top[pos] = cand;
        }
    }

    for (usize i = 0U; i < top_count; ++i) {
        const auto& tl = items_[top[i].index];
        (void)rasterizer.add_point_light(PointLight3D{
            .position = tl.position,
            .color = tl.color,
            .radius = tl.radius,
            .intensity = top[i].eff_intensity,
        });
    }
}

// --- FireballRenderer3D ---

void FireballRenderer3D::ensure_meshes() {
    if (outer_mesh_.empty()) {
        outer_mesh_.append_octahedron({0.0F, 0.0F, 0.0F}, {0.72F, 0.58F, 0.72F},
                                      Color{252U, 134U, 36U, 255U});
        outer_mesh_.append_octahedron({0.46F, -0.06F, 0.32F}, {0.46F, 0.40F, 0.46F},
                                      Color{232U, 68U, 24U, 255U});
        outer_mesh_.append_octahedron({-0.44F, 0.02F, 0.34F}, {0.44F, 0.38F, 0.44F},
                                      Color{248U, 114U, 32U, 255U});
        outer_mesh_.append_octahedron({0.38F, 0.14F, -0.42F}, {0.42F, 0.42F, 0.42F},
                                      Color{216U, 52U, 22U, 255U});
        outer_mesh_.append_octahedron({-0.40F, 0.18F, -0.36F}, {0.44F, 0.44F, 0.44F},
                                      Color{252U, 166U, 52U, 255U});
        outer_mesh_.append_octahedron({0.0F, 0.52F, 0.0F}, {0.42F, 0.36F, 0.42F},
                                      Color{255U, 204U, 72U, 255U});
    }
    if (core_mesh_.empty()) {
        core_mesh_.append_octahedron({0.0F, 0.08F, 0.0F}, {0.58F, 0.62F, 0.58F},
                                     Color{255U, 252U, 224U, 255U});
        core_mesh_.append_octahedron({0.34F, 0.22F, 0.20F}, {0.34F, 0.34F, 0.34F},
                                     Color{255U, 224U, 102U, 255U});
        core_mesh_.append_octahedron({-0.30F, 0.26F, -0.22F}, {0.32F, 0.32F, 0.32F},
                                     Color{255U, 224U, 102U, 255U});
    }
}

void FireballRenderer3D::draw(Rasterizer3D& rasterizer, const Fireball3DParams& params) {
    if (!finite_v3(params.position) || !std::isfinite(params.radius) ||
        !std::isfinite(params.progress_01) || params.radius <= 1.0e-4F) {
        return;
    }
    const f32 t = std::clamp(params.progress_01, 0.0F, 1.0F);
    if (t >= 1.0F) {
        return;
    }

    const f32 scale = params.radius * (0.40F + 0.78F * std::sin(t * kPi));
    if (!std::isfinite(scale) || scale <= 1.0e-4F) {
        return;
    }

    const f32 core_y_scale =
        std::isfinite(params.core_y_offset_scale) ? params.core_y_offset_scale : 0.25F;
    const f32 cull_r = scale * (1.6F + std::abs(core_y_scale)) + 0.25F;
    const CameraCullContext cull = CameraCullContext::from_rasterizer(rasterizer);
    if (std::isfinite(cull_r) && cull.is_culled(params.position, cull_r)) {
        return;
    }

    ensure_meshes();

    const f32 spin = std::isfinite(params.spin_rad) ? params.spin_rad : 0.0F;
    const f32 fade_start =
        std::isfinite(params.fade_start) ? std::clamp(params.fade_start, 0.0F, 0.99F) : 0.58F;
    const f32 core_cutoff =
        std::isfinite(params.core_cutoff) ? std::clamp(params.core_cutoff, 0.0F, 1.0F) : 0.68F;

    DrawParams3D outer_dp{};
    outer_dp.model = mat4_translation(params.position) * mat4_rotation_y(spin + t * 4.2F) *
                     mat4_scale({scale, scale, scale});
    outer_dp.tint = params.outer_tint;
    outer_dp.tint.a = 255U;
    outer_dp.unlit = false;
    outer_dp.emissive = (t < 0.55F) ? 0.65F : 0.22F;
    if (apply_bayer_fade(outer_dp, t, fade_start, 16U, 0U)) {
        rasterizer.draw_mesh(outer_mesh_, outer_dp);
    }

    if (t < core_cutoff) {
        const f32 core_t = std::clamp(t / std::max(0.01F, core_cutoff), 0.0F, 1.0F);
        const f32 core_scale = scale * 0.80F;
        DrawParams3D core_dp{};
        core_dp.model =
            mat4_translation(params.position + Vec3{0.0F, core_y_scale * scale, 0.0F}) *
            mat4_rotation_y(-spin * 1.3F - t * 6.0F) *
            mat4_scale({core_scale, core_scale, core_scale});
        core_dp.tint = params.core_tint;
        core_dp.tint.a = 255U;
        core_dp.unlit = true;
        core_dp.emissive = 1.0F;
        if (apply_bayer_fade(core_dp, core_t, 0.72F, 16U, 0U)) {
            rasterizer.draw_mesh(core_mesh_, core_dp);
        }
    }
}

// --- VfxScene3D ---

VfxScene3D::VfxScene3D(const VfxScene3DConfig& cfg)
    : particles(cfg.max_particles, cfg.rng_seed),
      shockwaves(cfg.max_shockwaves),
      decals(cfg.max_decals),
      spark_streaks(cfg.max_spark_streaks, cfg.rng_seed ^ 0x065D5F0D5733DFA3ULL),
      lights(cfg.max_lights) {}

void VfxScene3D::clear() noexcept {
    particles.clear();
    shockwaves.clear();
    decals.clear();
    spark_streaks.clear();
    lights.clear();
}

void VfxScene3D::update(f32 dt, f32 floor_y) noexcept {
    particles.update(dt, floor_y);
    shockwaves.update(dt);
    decals.update(dt);
    spark_streaks.update(dt, floor_y);
    lights.update(dt);
}

void VfxScene3D::submit_lights(Rasterizer3D& rasterizer, const Vec3* focus,
                               f32 max_dist_xz) const noexcept {
    lights.submit(rasterizer, focus, max_dist_xz);
}

void VfxScene3D::render_ground(Rasterizer3D& rasterizer, f32 decal_depth_bias,
                               f32 decal_max_dist_xz, f32 shockwave_depth_bias) {
    decals.render(rasterizer, decal_depth_bias, decal_max_dist_xz);
    shockwaves.render(rasterizer, shockwave_depth_bias);
}

void VfxScene3D::render_airborne(Rasterizer3D& rasterizer, f32 streak_depth_bias,
                                 f32 particle_dither_start, u8 particle_dither_level) {
    spark_streaks.render(rasterizer, streak_depth_bias);
    particles.render(rasterizer, particle_dither_start, particle_dither_level);
}

}  // namespace wope::fx
