#pragma once

/**
 * @file renderer3d.hpp
 * @brief Backend-agnostic CPU 3D perspective software rasterizer with Z-buffer,
 *        nearest-neighbor UV texturing, directional hemisphere lighting, and cutout Bayer dithering.
 */

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/pixel_buffer.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope {

class Renderer;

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

/// Owning CPU 3D pixel-art surface texture pairing PixelBuffer storage with UV wrap mode.
/// Safely copyable and movable because Texture3DView is produced on demand via view().
struct Texture3D {
    PixelBuffer pixels{};
    bool repeat{true};

    Texture3D() = default;
    explicit Texture3D(PixelBuffer buf, bool repeat_uv = true) noexcept
        : pixels(std::move(buf)), repeat(repeat_uv) {}

    [[nodiscard]] bool valid() const noexcept { return !pixels.empty(); }
    [[nodiscard]] u32 width() const noexcept { return pixels.width(); }
    [[nodiscard]] u32 height() const noexcept { return pixels.height(); }
    [[nodiscard]] Texture3DView view() const noexcept {
        return Texture3DView::from_pixel_buffer(pixels, repeat);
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

/// Principal world/local axis selector for procedural 3D primitives.
enum class Axis3D : u8 {
    X = 0U,
    Y = 1U,
    Z = 2U,
};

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

    /// Appends an upward-facing (+Y normal) quad on the XZ plane centered at `center`.
    void append_plane_xz(Vec3 center, Vec2 half_extents, Color color,
                         Vec2 uv_scale = {1.0F, 1.0F});

    /// Appends a subdivided upward-facing (+Y normal) XZ plane starting at `min_corner` with size `size_xz`.
    void append_subdivided_plane_xz(Vec3 min_corner, Vec2 size_xz, u32 tiles_x, u32 tiles_z,
                                    Color color, Vec2 uv_scale = {1.0F, 1.0F});

    /// Appends an extruded oriented wall prism along 2D XZ segment `[a, b]` with thickness and Y span.
    void append_oriented_wall_xz(Vec2 a, Vec2 b, f32 half_thick, f32 y_bot, f32 y_top,
                                 Color side_col, Color top_col, bool include_caps = false,
                                 f32 uv_u_scale = 0.5F);

    /// Appends a sloped 3D deck/soffit ribbon quad between cross-sections `[aL, aR]` at `y0` and `[bL, bR]` at `y1`.
    void append_sloped_ribbon_quad(Vec2 aL, Vec2 aR, Vec2 bL, Vec2 bR, f32 y0, f32 y1, Color color,
                                   bool face_down = false);

    /// Appends an axis-aligned box centered at `center` with `half_extents` and crisp per-face normals/UVs.
    void append_box(Vec3 center, Vec3 half_extents, Color color, u8 face_mask = box_face::kAll,
                    Vec2 uv_scale = {1.0F, 1.0F});

    /// Appends a tapered frustum/trapezoid box (bottom half-extents vs top half-extents) for sloped armor/bevels.
    void append_tapered_box(Vec3 center, Vec3 bottom_half, Vec3 top_half, f32 half_height,
                            Color color, u8 face_mask = box_face::kAll);

    /// Appends a vertical cylinder centered at `center` with `radius`, `height`, and `segments`.
    void append_cylinder(Vec3 center, f32 radius, f32 height, u32 segments, Color color,
                         bool cap_top = true, bool cap_bottom = false);

    /// Appends a cylinder aligned along `axis` (X, Y, or Z) with verified CCW outward winding and unit normals.
    void append_cylinder_axis(Vec3 center, f32 radius, f32 length, u32 segments, Axis3D axis,
                              Color color, bool cap_pos = true, bool cap_neg = true);

    /// Appends an octahedron/diamond centered at `center` with per-axis radii.
    void append_octahedron(Vec3 center, Vec3 radii, Color color);

    /// Appends a vertical cone with circular base centered at `base_center` and apex at `base_center.y + height`.
    void append_cone(Vec3 base_center, f32 radius, f32 height, i32 segments, Color color,
                     bool cap_base = true);

    /// Appends an upward-facing (+Y normal) flat annulus ring on the XZ plane centered at `center`.
    void append_ring_xz(Vec3 center, f32 inner_radius, f32 outer_radius, i32 segments, Color color);

    /// Appends a UV sphere centered at `center` with `radius`, `stacks`, and `slices`.
    void append_sphere(Vec3 center, f32 radius, i32 stacks, i32 slices, Color color);

    /// Appends another mesh transformed by `transform`, transforming both positions and normals.
    void append_mesh(const Mesh3D& other, const Mat4& transform);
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

/// Parameter target for OrbitCameraRig3D (spherical pitch/yaw/distance/FOV + follow weight).
struct OrbitCameraPreset3D {
    f32 pitch_deg{60.0F};
    f32 yaw_deg{0.0F};
    f32 distance{40.0F};
    f32 fov_deg{40.0F};
    f32 follow_weight{0.0F};
    f32 near_z{2.0F};
    f32 far_z{140.0F};
};

/// Smoothly blended 3D top-down / orbit perspective camera controller with target follow & trauma shake.
class OrbitCameraRig3D {
public:
    OrbitCameraRig3D() = default;

    void set_anchor_focus(Vec3 anchor) noexcept { anchor_focus_ = anchor; }
    void set_target_preset(const OrbitCameraPreset3D& preset) noexcept { target_preset_ = preset; }
    void set_blend_speed(f32 speed) noexcept { blend_speed_ = speed; }
    void set_shake_params(f32 amplitude, f32 decay_rate = 1.9F) noexcept {
        shake_amplitude_ = amplitude;
        trauma_decay_ = decay_rate;
    }

    /// Immediately snaps current and previous pitch, yaw, distance, FOV, and focus to target values.
    void snap_to_target() noexcept;

    /// Snapshots current camera state as the previous tick pose for sub-tick render interpolation.
    void capture_previous() noexcept;

    void add_trauma(f32 amount) noexcept;
    void clear_trauma() noexcept { trauma_ = 0.0F; }
    [[nodiscard]] f32 trauma() const noexcept { return trauma_; }

    /// Advances camera interpolation, target follow, and trauma decay.
    /// Pass `follow_pos = nullptr` when no dynamic subject should bias focus away from `anchor_focus`.
    void update(f32 dt, const Vec3* follow_pos = nullptr) noexcept;

    /// Builds a Camera3D interpolated between the previous snapshot and current state using `alpha` in `[0, 1]`.
    [[nodiscard]] Camera3D build_camera(f32 alpha = 1.0F) const noexcept;
    [[nodiscard]] Vec3 current_focus() const noexcept { return current_focus_; }

private:
    OrbitCameraPreset3D target_preset_{};
    f32 pitch_deg_{60.0F};
    f32 yaw_deg_{0.0F};
    f32 distance_{40.0F};
    f32 fov_deg_{40.0F};
    Vec3 anchor_focus_{0.0F, 0.0F, 0.0F};
    Vec3 current_focus_{0.0F, 0.0F, 0.0F};
    f32 prev_pitch_deg_{60.0F};
    f32 prev_yaw_deg_{0.0F};
    f32 prev_distance_{40.0F};
    f32 prev_fov_deg_{40.0F};
    Vec3 prev_focus_{0.0F, 0.0F, 0.0F};
    f32 blend_speed_{7.5F};
    f32 trauma_{0.0F};
    f32 prev_trauma_{0.0F};
    f32 trauma_decay_{1.9F};
    f32 shake_amplitude_{0.65F};
    f32 shake_clock_{0.0F};
    f32 prev_shake_clock_{0.0F};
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

/// Bundles sky gradient colors and directional lighting/fog for one-call scene setup.
struct Atmosphere3D {
    Color sky_top{26U, 52U, 88U, 255U};
    Color sky_bottom{68U, 108U, 146U, 255U};
    DirectionalLight3D light{};
};

struct PointLight3D {
    Vec3 position{0.0F, 0.0F, 0.0F};
    Color color{255U, 220U, 160U, 255U};
    f32 radius{8.0F};
    f32 intensity{1.0F};
};

struct DrawParams3D {
    Mat4 model{mat4_identity()};
    Texture3DView texture{};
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
    /// Additive unlit albedo boost (0 = standard lit, 1 = full self-illuminated glow).
    f32 emissive{0.0F};
    /// Grazing-angle Fresnel rim highlight strength (0 = off).
    f32 rim_strength{0.0F};
    Color rim_color{255U, 255U, 255U, 255U};
};

/// Computes a 4x4 Bayer opacity level in `[min_level, max_level]` (clamped to `0..16`).
/// Holds at `max_level` while `progress_01 <= fade_start`, then fades linearly to `min_level` at `1.0`.
[[nodiscard]] inline u8 compute_bayer_fade_level(f32 progress_01, f32 fade_start = 0.65F,
                                                 u8 max_level = 16U, u8 min_level = 0U) noexcept {
    const u8 hi = std::min<u8>(16U, max_level);
    const u8 lo = std::min<u8>(hi, min_level);
    if (!std::isfinite(progress_01)) {
        return hi;
    }
    const f32 p = std::clamp(progress_01, 0.0F, 1.0F);
    const f32 start = std::isfinite(fade_start) ? std::clamp(fade_start, 0.0F, 1.0F) : 0.65F;
    if (p <= start) {
        return hi;
    }
    if (p >= 1.0F || start >= 1.0F) {
        return lo;
    }
    const f32 span = std::max(1.0e-5F, 1.0F - start);
    const f32 remain = std::clamp((1.0F - p) / span, 0.0F, 1.0F);
    const f32 interp = static_cast<f32>(lo) + static_cast<f32>(hi - lo) * remain;
    const i32 rounded = static_cast<i32>(std::lround(interp));
    return static_cast<u8>(std::clamp(rounded, static_cast<i32>(lo), static_cast<i32>(hi)));
}

/// Applies progressive 4x4 Bayer cutout dithering to `params` based on `progress_01`.
/// Returns false when the computed level is 0 so the caller can skip drawing.
[[nodiscard]] inline bool apply_bayer_fade(DrawParams3D& params, f32 progress_01,
                                           f32 fade_start = 0.65F, u8 max_level = 16U,
                                           u8 min_level = 0U) noexcept {
    const u8 level = compute_bayer_fade_level(progress_01, fade_start, max_level, min_level);
    if (level == 0U) {
        params.dither_stipple = true;
        params.dither_level = 0U;
        return false;
    }
    params.dither_stipple = (level < 16U);
    params.dither_level = level;
    return true;
}

struct Rasterizer3DStats {
    u32 triangles_submitted{0U};
    u32 triangles_rasterized{0U};
    u32 pixels_shaded{0U};
};

/// Crisp CPU perspective 3D rasterizer writing to an opaque PixelBuffer + float Z-buffer.
class Rasterizer3D {
public:
    static constexpr usize kMaxPointLights = 8U;

    Rasterizer3D() = default;
    Rasterizer3D(u32 width, u32 height);

    void resize(u32 width, u32 height);
    void clear(Color bg_color) noexcept;
    void clear_vertical_gradient(Color top_color, Color bottom_color) noexcept;
    /// Sets directional lighting and clears the framebuffer with the atmosphere sky gradient.
    void apply_atmosphere(const Atmosphere3D& atmosphere) noexcept;

    void set_camera(const Camera3D& camera) noexcept;
    void set_light(const DirectionalLight3D& light) noexcept;

    void clear_point_lights() noexcept;
    bool add_point_light(const PointLight3D& light) noexcept;
    [[nodiscard]] usize point_light_count() const noexcept { return point_light_count_; }

    void draw_mesh(const Mesh3D& mesh, const DrawParams3D& params = {});

    /// Draws a grounded cutout Bayer-stippled contact shadow on the XZ plane without writing depth.
    void draw_contact_shadow(Vec3 world_pos, f32 size_x, f32 size_z,
                             Color color = Color{8U, 10U, 14U, 255U}, u8 dither_level = 8U,
                             f32 y_offset = 0.025F);

    /// Draws a 3D world-space line segment with Z-buffer occlusion testing (ideal for debug boxes/tracers).
    void draw_line_3d(Vec3 a, Vec3 b, Color color, f32 depth_bias = -0.002F,
                      bool write_depth = true);

    /// Draws a 3D wireframe axis-aligned bounding box (for collider/debug visualization).
    void draw_aabb_wireframe(Vec3 min_pt, Vec3 max_pt, Color color);

    /// Scans the Z-buffer for 4-neighbor depth discontinuities and darkens silhouette edges (keeps a == 255).
    void apply_depth_outline(f32 depth_threshold = 0.012F,
                             Color outline_color = Color{14U, 16U, 22U, 255U},
                             f32 max_depth = 0.995F) noexcept;

    /// Applies an ordered 4x4 Bayer-dithered vignette around screen edges (keeps a == 255).
    void apply_bayer_vignette(f32 intensity, Color tint = Color{10U, 12U, 18U, 255U},
                              f32 inner_radius = 0.52F) noexcept;

    /// Applies an ordered 4x4 Bayer-dithered full-screen color flash (keeps a == 255).
    void apply_color_flash(Color tint, f32 strength) noexcept;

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
    void ensure_contact_shadow_mesh();

    u32 width_{0U};
    u32 height_{0U};
    PixelBuffer color_buffer_{};
    std::vector<f32> depth_buffer_{};
    Camera3D camera_{};
    Mat4 view_proj_{mat4_identity()};
    DirectionalLight3D light_{};
    Vec3 light_dir_norm_{0.35F, 0.85F, 0.40F};
    std::array<PointLight3D, kMaxPointLights> point_lights_{};
    usize point_light_count_{0U};
    Rasterizer3DStats stats_{};

    // Reusable per-draw vertex cache & cached shadow quad to avoid per-call heap allocations.
    std::vector<ClipVertex> transformed_verts_{};
    Mesh3D contact_shadow_mesh_{};
};

/// Owns a streaming Renderer texture for presenting a CPU Rasterizer3D color buffer each frame.
class Viewport3D : NonCopyable {
public:
    Viewport3D() = default;
    ~Viewport3D() = default;

    bool initialize(Renderer& renderer, u32 width, u32 height,
                    ScaleMode scale_mode = ScaleMode::PixelArt);
    bool resize(Renderer& renderer, u32 width, u32 height);
    void shutdown(Renderer& renderer) noexcept;

    /// Uploads `rasterizer.color_buffer()` and blits it into `dst` on the current render target.
    bool present(Renderer& renderer, const Rasterizer3D& rasterizer, const RectF& dst);
    /// Uploads an opaque RGBA `PixelBuffer` and blits it into `dst` on the current render target.
    bool present(Renderer& renderer, const PixelBuffer& buffer, const RectF& dst);

    [[nodiscard]] bool valid() const noexcept { return texture_.valid(); }
    [[nodiscard]] u32 width() const noexcept { return width_; }
    [[nodiscard]] u32 height() const noexcept { return height_; }
    [[nodiscard]] TextureHandle texture() const noexcept { return texture_; }

private:
    TextureHandle texture_{};
    u32 width_{0U};
    u32 height_{0U};
    ScaleMode scale_mode_{ScaleMode::PixelArt};
};

}  // namespace wope
