#pragma once

/**
 * @file effects3d.hpp
 * @brief Reusable O(1) ring-evicting 3D debris/spark particle buffer for wope::Rasterizer3D.
 */

#include <vector>

#include "wope/core/rng.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"
#include "wope/renderer/renderer3d.hpp"

namespace wope::fx {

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

/// Capped O(1) ring-evicting 3D particle buffer with gravity, ground bounce, spin, and Bayer fade.
class ParticleBuffer3D {
public:
    explicit ParticleBuffer3D(usize max_count = 220U, u64 rng_seed = 0x51A7BEEF12345678ULL);

    void set_capacity(usize max_count);
    void reseed(u64 rng_seed) noexcept { rng_ = DeterministicRng{rng_seed}; }
    void clear() noexcept;

    void emit(const Particle3D& particle);
    void emit_burst(const ParticleBurstParams3D& params);

    void update(f32 dt, f32 floor_y = 0.0F, f32 bounce_restitution = 0.35F,
                f32 ground_friction = 0.65F) noexcept;

    /// Renders all active particles using `unit_mesh` (expected unit scale around origin).
    void render(Rasterizer3D& rasterizer, const Mesh3D& unit_mesh,
                f32 dither_start_ratio = 0.72F, u8 dither_level = 8U) const;

    /// Renders all active particles using an internal cached unit cube mesh.
    void render(Rasterizer3D& rasterizer, f32 dither_start_ratio = 0.72F,
                u8 dither_level = 8U);

    [[nodiscard]] usize size() const noexcept { return particles_.size(); }
    [[nodiscard]] usize capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool empty() const noexcept { return particles_.empty(); }

private:
    void ensure_unit_cube();

    usize capacity_{220U};
    usize overwrite_idx_{0U};
    DeterministicRng rng_{0x51A7BEEF12345678ULL};
    std::vector<Particle3D> particles_{};
    Mesh3D unit_cube_{};
};

}  // namespace wope::fx
