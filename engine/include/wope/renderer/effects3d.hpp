#pragma once

/**
 * @file effects3d.hpp
 * @brief Reusable O(1) ring-evicting 3D visual SFX buffers for wope::Rasterizer3D:
 *        styled debris/smoke/spark particles, expanding shockwave rings, ground decals,
 *        and 3D motion/spark line streaks.
 */

#include <vector>

#include "wope/core/rng.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"
#include "wope/renderer/renderer3d.hpp"

namespace wope::fx {

/// Built-in mesh kind selectors for Particle3D::mesh_kind.
namespace particle_mesh {
inline constexpr u8 kCube = 0U;   // Default crisp cube / debris chunk
inline constexpr u8 kPuff = 1U;   // Low-poly sphere / octahedron smoke or flash puff
inline constexpr u8 kShard = 2U;  // Elongated shard / spark sliver
}  // namespace particle_mesh

struct Particle3D {
    Vec3 pos{0.0F, 0.0F, 0.0F};
    Vec3 vel{0.0F, 0.0F, 0.0F};
    Vec3 rot{0.0F, 0.0F, 0.0F};
    Vec3 spin{0.0F, 0.0F, 0.0F};
    Color color{255U, 255U, 255U, 255U};
    f32 size{0.2F};
    f32 life{0.0F};
    f32 max_life{0.5F};
    f32 gravity{14.0F};
    bool unlit{false};
    // Extended visual polish fields (backward-compatible defaults):
    f32 end_size{-1.0F};              // < 0 uses legacy shrink: size * (1 - 0.55 * life_t)
    Color end_color{0U, 0U, 0U, 0U};  // Target color when lerp_color == true
    bool lerp_color{false};
    f32 drag{0.0F};                   // Exponential velocity drag rate (1/s)
    bool progressive_dither{false};   // Smoothly steps Bayer dither_level 16 -> 0 over age
    f32 emissive{0.0F};               // Emissive boost passed to DrawParams3D
    u8 mesh_kind{particle_mesh::kCube};
};

struct ParticleBurstParams3D {
    Vec3 origin{0.0F, 0.0F, 0.0F};
    Color color_a{255U, 228U, 152U, 255U};
    Color color_b{252U, 152U, 56U, 255U};
    u32 count{8U};
    f32 speed{4.5F};
    f32 size{0.22F};
    f32 min_life{0.35F};
    f32 max_life{0.70F};
    f32 gravity{16.0F};
    f32 spread_xz{0.45F};
    f32 spread_y{0.35F};
    bool unlit{false};
};

struct SmokePlumeParams3D {
    Vec3 origin{0.0F, 0.0F, 0.0F};
    Color start_color{96U, 92U, 88U, 255U};
    Color end_color{204U, 208U, 214U, 255U};
    u32 count{6U};
    f32 rise_speed{2.4F};
    f32 horizontal_speed{0.9F};
    f32 start_size{0.28F};
    f32 end_size{0.85F};
    f32 min_life{0.75F};
    f32 max_life{1.45F};
    f32 spread_xz{0.35F};
    f32 spread_y{0.18F};
    f32 buoyancy{1.2F};  // Upward acceleration (applied as negative gravity)
    f32 drag{1.6F};
    f32 emissive{0.0F};
};

struct SparkBurstParams3D {
    Vec3 origin{0.0F, 0.0F, 0.0F};
    Vec3 bias_dir{0.0F, 0.4F, 0.0F};
    Color start_color{255U, 248U, 196U, 255U};
    Color end_color{255U, 118U, 28U, 255U};
    u32 count{10U};
    f32 min_speed{5.0F};
    f32 max_speed{11.0F};
    f32 size{0.14F};
    f32 end_size{0.04F};
    f32 min_life{0.18F};
    f32 max_life{0.42F};
    f32 gravity{22.0F};
    f32 drag{1.2F};
    f32 spread_xz{0.20F};
    f32 spread_y{0.15F};
    f32 emissive{1.0F};
};

struct DestructionBurstParams3D {
    Vec3 origin{0.0F, 0.0F, 0.0F};
    Vec3 impact_dir{0.0F, 0.0F, 0.0F};
    Color debris_color_a{176U, 124U, 78U, 255U};
    Color debris_color_b{118U, 82U, 54U, 255U};
    Color smoke_start_color{236U, 138U, 48U, 255U};
    Color smoke_end_color{76U, 78U, 84U, 255U};
    Color flash_color{255U, 244U, 178U, 255U};
    u32 debris_count{10U};
    u32 smoke_count{6U};
    u32 spark_count{8U};
    f32 scale{1.0F};
};

/// Capped O(1) ring-evicting 3D particle buffer with gravity, drag, bounce, spin, color/size ramps,
/// styled puff/shard/cube meshes, and progressive Bayer fade.
class ParticleBuffer3D {
public:
    explicit ParticleBuffer3D(usize max_count = 220U, u64 rng_seed = 0x51A7BEEF12345678ULL);

    void set_capacity(usize max_count);
    void reseed(u64 rng_seed) noexcept { rng_ = DeterministicRng{rng_seed}; }
    void clear() noexcept;

    void emit(const Particle3D& particle);
    void emit_burst(const ParticleBurstParams3D& params);
    void emit_smoke_plume(const SmokePlumeParams3D& params);
    void emit_sparks(const SparkBurstParams3D& params);
    void emit_destruction_burst(const DestructionBurstParams3D& params);

    void update(f32 dt, f32 floor_y = 0.0F, f32 bounce_restitution = 0.35F,
                f32 ground_friction = 0.65F) noexcept;

    /// Renders all active particles using `unit_mesh` (expected unit scale around origin).
    void render(Rasterizer3D& rasterizer, const Mesh3D& unit_mesh,
                f32 dither_start_ratio = 0.72F, u8 dither_level = 8U) const;

    /// Renders active particles, selecting `puff_mesh` when `mesh_kind == particle_mesh::kPuff`.
    void render(Rasterizer3D& rasterizer, const Mesh3D& unit_mesh, const Mesh3D* puff_mesh,
                f32 dither_start_ratio = 0.72F, u8 dither_level = 8U) const;

    /// Renders active particles selecting cube, puff, or shard meshes per `Particle3D::mesh_kind`.
    void render_styled(Rasterizer3D& rasterizer, const Mesh3D& cube_mesh,
                       const Mesh3D* puff_mesh, const Mesh3D* shard_mesh = nullptr,
                       f32 dither_start_ratio = 0.72F, u8 dither_level = 8U) const;

    /// Renders all active particles using internal cached cube, low-poly puff sphere, and shard meshes.
    void render(Rasterizer3D& rasterizer, f32 dither_start_ratio = 0.72F,
                u8 dither_level = 8U);

    [[nodiscard]] usize size() const noexcept { return particles_.size(); }
    [[nodiscard]] usize capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool empty() const noexcept { return particles_.empty(); }
    [[nodiscard]] const std::vector<Particle3D>& particles() const noexcept { return particles_; }

private:
    void ensure_builtin_meshes();

    usize capacity_{220U};
    usize overwrite_idx_{0U};
    DeterministicRng rng_{0x51A7BEEF12345678ULL};
    std::vector<Particle3D> particles_{};
    Mesh3D unit_cube_{};
    Mesh3D unit_puff_{};
    Mesh3D unit_shard_{};
};

struct Shockwave3D {
    Vec3 center{0.0F, 0.04F, 0.0F};
    Color color{255U, 224U, 128U, 255U};
    Color end_color{255U, 112U, 36U, 255U};
    f32 start_radius{0.35F};
    f32 end_radius{4.5F};
    f32 life{0.0F};
    f32 max_life{0.42F};
    f32 emissive{0.85F};
    bool lerp_color{true};
};

/// Capped ring-evicting buffer of expanding XZ ground shockwave rings with progressive Bayer fade.
class ShockwaveBuffer3D {
public:
    explicit ShockwaveBuffer3D(usize max_count = 32U);

    void set_capacity(usize max_count);
    void clear() noexcept;

    void emit(const Shockwave3D& wave);
    void update(f32 dt) noexcept;

    /// Renders active shockwaves using a caller-supplied unit XZ ring mesh (outer radius 1.0).
    void render(Rasterizer3D& rasterizer, const Mesh3D& ring_mesh,
                f32 depth_bias = -0.0006F) const;

    /// Renders active shockwaves using an internal cached unit XZ ring mesh.
    void render(Rasterizer3D& rasterizer, f32 depth_bias = -0.0006F);

    [[nodiscard]] usize size() const noexcept { return items_.size(); }
    [[nodiscard]] usize capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }
    [[nodiscard]] const std::vector<Shockwave3D>& items() const noexcept { return items_; }

private:
    void ensure_unit_ring();

    usize capacity_{32U};
    usize overwrite_idx_{0U};
    std::vector<Shockwave3D> items_{};
    Mesh3D unit_ring_{};
};

enum class DecalShape3D : u8 {
    Quad = 0U,
    Disc = 1U,
    Ring = 2U,
};

struct Decal3D {
    Vec3 center{0.0F, 0.02F, 0.0F};
    Vec2 half_extents{0.6F, 0.6F};
    f32 yaw_rad{0.0F};
    Color color{22U, 20U, 24U, 255U};
    f32 life{0.0F};
    f32 max_life{8.0F};           // <= 0 means permanent until ring-evicted
    f32 fade_start_ratio{0.70F};  // Begins Bayer fade-out after this fraction of lifetime
    u8 base_dither_level{12U};    // Base 4x4 Bayer opacity (0..16; 16 = fully solid)
    DecalShape3D shape{DecalShape3D::Disc};
};

/// Capped FIFO ring-evicting buffer of XZ ground decals (scorch marks, craters, footprints, oil).
class DecalBuffer3D {
public:
    explicit DecalBuffer3D(usize max_count = 128U);

    void set_capacity(usize max_count);
    void clear() noexcept;

    void emit(const Decal3D& decal);
    void update(f32 dt) noexcept;

    /// Renders active decals in oldest-to-newest order with `write_depth = false` and depth bias.
    void render(Rasterizer3D& rasterizer, f32 depth_bias = -0.0004F);

    [[nodiscard]] usize size() const noexcept { return count_; }
    [[nodiscard]] usize capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool empty() const noexcept { return count_ == 0U; }

private:
    void ensure_builtin_meshes();

    usize capacity_{128U};
    usize head_{0U};
    usize count_{0U};
    std::vector<Decal3D> items_{};
    Mesh3D quad_mesh_{};
    Mesh3D disc_mesh_{};
    Mesh3D ring_mesh_{};
};

struct SparkStreak3D {
    Vec3 pos{0.0F, 0.0F, 0.0F};
    Vec3 vel{0.0F, 0.0F, 0.0F};
    Color color{255U, 240U, 152U, 255U};
    Color tail_color{255U, 128U, 36U, 255U};
    f32 length_scale{0.055F};  // Trail offset = vel * length_scale
    f32 life{0.0F};
    f32 max_life{0.25F};
    f32 gravity{18.0F};
    f32 drag{1.5F};
};

/// Capped ring-evicting buffer of fast 3D motion/spark line streaks rendered with draw_line_3d.
class SparkStreakBuffer3D {
public:
    explicit SparkStreakBuffer3D(usize max_count = 96U, u64 rng_seed = 0x57EA4123456789ABULL);

    void set_capacity(usize max_count);
    void reseed(u64 rng_seed) noexcept { rng_ = DeterministicRng{rng_seed}; }
    void clear() noexcept;

    void emit(const SparkStreak3D& streak);
    void emit_burst(Vec3 origin, Vec3 bias_dir, u32 count, f32 speed = 10.0F,
                    Color color = Color{255U, 244U, 172U, 255U}, f32 max_life = 0.28F);

    void update(f32 dt, f32 floor_y = 0.0F, f32 bounce_restitution = 0.45F) noexcept;
    void render(Rasterizer3D& rasterizer, f32 depth_bias = -0.002F) const;

    [[nodiscard]] usize size() const noexcept { return items_.size(); }
    [[nodiscard]] usize capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }
    [[nodiscard]] const std::vector<SparkStreak3D>& items() const noexcept { return items_; }

private:
    usize capacity_{96U};
    usize overwrite_idx_{0U};
    DeterministicRng rng_{0x57EA4123456789ABULL};
    std::vector<SparkStreak3D> items_{};
};

}  // namespace wope::fx
