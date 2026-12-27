#pragma once

/**
 * @file renderer3d.hpp
 * @brief Backend-agnostic CPU 3D perspective software rasterizer with Z-buffer,
 *        nearest-neighbor UV texturing, directional hemisphere lighting, and cutout Bayer dithering.
 */

#include <vector>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/pixel_buffer.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {

struct Vertex3D {
    Vec3 position{0.0F, 0.0F, 0.0F};
    Vec3 normal{0.0F, 1.0F, 0.0F};
    Vec2 uv{0.0F, 0.0F};
    Color color{255U, 255U, 255U, 255U};
};

/// Non-owning view over an RGBA32 pixel buffer for nearest-neighbor 3D texture sampling.
struct Texture3DView {
    u32 width{0U};
    u32 height{0U};
    const u8* rgba_pixels{nullptr};
    bool repeat{true};

    [[nodiscard]] static Texture3DView from_pixel_buffer(const PixelBuffer& buf,
                                                         bool repeat_uv = true) noexcept {
        return Texture3DView{
            .width = buf.width(),
            .height = buf.height(),
            .rgba_pixels = buf.empty() ? nullptr : buf.data(),
            .repeat = repeat_uv,
        };
    }

    [[nodiscard]] bool valid() const noexcept {
        return width > 0U && height > 0U && rgba_pixels != nullptr;
    }
};

/// Face bitmask flags for Mesh3D::append_box.
namespace box_face {
inline constexpr u8 kPosY = 1U << 0U;  // Top
inline constexpr u8 kNegY = 1U << 1U;  // Bottom
inline constexpr u8 kPosZ = 1U << 2U;  // South (front toward camera)
inline constexpr u8 kNegZ = 1U << 3U;  // North (back)
inline constexpr u8 kPosX = 1U << 4U;  // East (right)
inline constexpr u8 kNegX = 1U << 5U;  // West (left)
inline constexpr u8 kAll = 0x3FU;
inline constexpr u8 kTopAndSides = kPosY | kPosZ | kNegZ | kPosX | kNegX;
}  // namespace box_face

struct Mesh3D {
    std::vector<Vertex3D> vertices{};
    std::vector<u32> indices{};

    void clear() noexcept {
        vertices.clear();
        indices.clear();
    }

    [[nodiscard]] bool empty() const noexcept { return indices.empty(); }

    void append_quad(const Vertex3D& v0, const Vertex3D& v1, const Vertex3D& v2,
                     const Vertex3D& v3);
    void append_triangle(const Vertex3D& v0, const Vertex3D& v1, const Vertex3D& v2);

    /// Appends an axis-aligned box centered at `center` with `half_extents` and crisp per-face normals/UVs.
    void append_box(Vec3 center, Vec3 half_extents, Color color, u8 face_mask = box_face::kAll,
                    Vec2 uv_scale = {1.0F, 1.0F});

    /// Appends a tapered frustum/trapezoid box (bottom half-extents vs top half-extents) for sloped armor/bevels.
    void append_tapered_box(Vec3 center, Vec3 bottom_half, Vec3 top_half, f32 half_height,
                            Color color, u8 face_mask = box_face::kAll);

    /// Appends a vertical cylinder centered at `center` with `radius`, `height`, and `segments`.
    void append_cylinder(Vec3 center, f32 radius, f32 height, u32 segments, Color color,
                         bool cap_top = true, bool cap_bottom = false);

    /// Appends an octahedron/diamond centered at `center` with per-axis radii.
    void append_octahedron(Vec3 center, Vec3 radii, Color color);
};

struct Camera3D {
    Vec3 eye{0.0F, 20.0F, 20.0F};
    Vec3 target{0.0F, 0.0F, 0.0F};
    Vec3 up{0.0F, 1.0F, 0.0F};
    f32 fov_y_rad{0.70F};
    f32 near_z{0.5F};
    f32 far_z{160.0F};

    [[nodiscard]] Mat4 view_matrix() const noexcept { return mat4_look_at(eye, target, up); }
    [[nodiscard]] Mat4 projection_matrix(f32 aspect) const noexcept {
        return mat4_perspective(fov_y_rad, aspect, near_z, far_z);
    }
    [[nodiscard]] Mat4 view_projection(f32 aspect) const noexcept {
        return projection_matrix(aspect) * view_matrix();
    }

    /// Projects a world point to 2D pixel coordinates inside (viewport_w, viewport_h).
    /// Returns false if the point is behind the near plane.
    [[nodiscard]] bool project_to_screen(Vec3 world_pos, u32 viewport_w, u32 viewport_h,
                                         Vec2& out_screen, f32* out_depth = nullptr) const noexcept;
};

struct DirectionalLight3D {
    /// Unit direction pointing TOWARD the light source.
    Vec3 direction{0.35F, 0.85F, 0.40F};
    Color sun_color{255U, 248U, 232U, 255U};
    Color sky_ambient{118U, 134U, 162U, 255U};
    Color ground_ambient{52U, 46U, 58U, 255U};
    f32 ambient_strength{0.42F};
    f32 diffuse_strength{0.72F};
    Color fog_color{20U, 24U, 34U, 255U};
    f32 fog_start{48.0F};
    f32 fog_end{96.0F};
    bool enable_fog{false};
};

struct DrawParams3D {
    Mat4 model{mat4_identity()};
    const Texture3DView* texture{nullptr};
    Color tint{255U, 255U, 255U, 255U};
    f32 specular_strength{0.0F};
    f32 shininess{16.0F};
    f32 depth_bias{0.0F};
    bool unlit{false};
    bool double_sided{false};
    /// When true, uses ordered 4x4 Bayer cutout dithering (opacity in 0..16, where 8 = 50% stipple).
    bool dither_stipple{false};
    u8 dither_level{8U};
    u8 dither_phase{0U};
    bool write_depth{true};
};

struct Rasterizer3DStats {
    u32 triangles_submitted{0U};
    u32 triangles_rasterized{0U};
    u32 pixels_shaded{0U};
};

/// Crisp CPU perspective 3D rasterizer writing to an opaque PixelBuffer + float Z-buffer.
class Rasterizer3D {
public:
    Rasterizer3D() = default;
    Rasterizer3D(u32 width, u32 height);

    void resize(u32 width, u32 height);
    void clear(Color bg_color) noexcept;
    void clear_vertical_gradient(Color top_color, Color bottom_color) noexcept;

    void set_camera(const Camera3D& camera) noexcept;
    void set_light(const DirectionalLight3D& light) noexcept;

    void draw_mesh(const Mesh3D& mesh, const DrawParams3D& params = {});

    /// Draws a 3D world-space line segment with Z-buffer occlusion testing (ideal for debug boxes/tracers).
    void draw_line_3d(Vec3 a, Vec3 b, Color color, f32 depth_bias = -0.002F);

    /// Draws a 3D wireframe axis-aligned bounding box (for collider/debug visualization).
    void draw_aabb_wireframe(Vec3 min_pt, Vec3 max_pt, Color color);

    [[nodiscard]] u32 width() const noexcept { return width_; }
    [[nodiscard]] u32 height() const noexcept { return height_; }
    [[nodiscard]] const PixelBuffer& color_buffer() const noexcept { return color_buffer_; }
    [[nodiscard]] const std::vector<f32>& depth_buffer() const noexcept { return depth_buffer_; }
    [[nodiscard]] const Camera3D& camera() const noexcept { return camera_; }
    [[nodiscard]] const Rasterizer3DStats& stats() const noexcept { return stats_; }

private:
    struct ClipVertex {
        Vec4 clip{};
        Vec3 light_rgb{};
        Vec2 uv{};
        f32 fog_factor{0.0F};
    };

    void rasterize_clipped_triangle(const ClipVertex& v0, const ClipVertex& v1,
                                    const ClipVertex& v2, const DrawParams3D& params) noexcept;

    u32 width_{0U};
    u32 height_{0U};
    PixelBuffer color_buffer_{};
    std::vector<f32> depth_buffer_{};
    Camera3D camera_{};
    Mat4 view_proj_{mat4_identity()};
    DirectionalLight3D light_{};
    Vec3 light_dir_norm_{0.35F, 0.85F, 0.40F};
    Rasterizer3DStats stats_{};

    // Reusable per-draw vertex cache to avoid per-call heap allocations.
    std::vector<ClipVertex> transformed_verts_{};
};

}  // namespace wope
