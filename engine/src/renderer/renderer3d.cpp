#include "wope/renderer/renderer3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "wope/renderer/renderer.hpp"

namespace wope {

namespace {

[[nodiscard]] inline u8 clamp_u8(f32 v) noexcept {
    if (v <= 0.0F) {
        return 0U;
    }
    if (v >= 255.0F) {
        return 255U;
    }
    return static_cast<u8>(v + 0.5F);
}

struct Mat3 {
    f32 m[9]{
        1.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 1.0F,
    };
};

/// Computes the cofactor matrix (inverse-transpose up to positive scale) of the upper 3x3 of a column-major Mat4.
[[nodiscard]] inline Mat3 compute_normal_matrix(const Mat4& model) noexcept {
    const f32 a00 = model.elements[0];
    const f32 a10 = model.elements[1];
    const f32 a20 = model.elements[2];
    const f32 a01 = model.elements[4];
    const f32 a11 = model.elements[5];
    const f32 a21 = model.elements[6];
    const f32 a02 = model.elements[8];
    const f32 a12 = model.elements[9];
    const f32 a22 = model.elements[10];

    Mat3 n{};
    // Column 0
    n.m[0] = a11 * a22 - a12 * a21;
    n.m[1] = a02 * a21 - a01 * a22;
    n.m[2] = a01 * a12 - a02 * a11;
    // Column 1
    n.m[3] = a12 * a20 - a10 * a22;
    n.m[4] = a00 * a22 - a02 * a20;
    n.m[5] = a02 * a10 - a00 * a12;
    // Column 2
    n.m[6] = a10 * a21 - a11 * a20;
    n.m[7] = a01 * a20 - a00 * a21;
    n.m[8] = a00 * a11 - a01 * a10;

    // Preserve outward orientation if determinant is negative (reflected transform).
    const f32 det = a00 * n.m[0] + a01 * n.m[3] + a02 * n.m[6];
    if (det < 0.0F) {
        for (f32& c : n.m) {
            c = -c;
        }
    }
    return n;
}

[[nodiscard]] inline Vec3 mul_mat3(const Mat3& m, Vec3 v) noexcept {
    return Vec3{
        m.m[0] * v.x + m.m[3] * v.y + m.m[6] * v.z,
        m.m[1] * v.x + m.m[4] * v.y + m.m[7] * v.z,
        m.m[2] * v.x + m.m[5] * v.y + m.m[8] * v.z,
    };
}

[[nodiscard]] inline f32 edge_func(f32 ax, f32 ay, f32 bx, f32 by, f32 px, f32 py) noexcept {
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

}  // namespace

void Mesh3D::append_quad(const Vertex3D& v0, const Vertex3D& v1, const Vertex3D& v2,
                         const Vertex3D& v3) {
    const u32 base = static_cast<u32>(vertices.size());
    vertices.push_back(v0);
    vertices.push_back(v1);
    vertices.push_back(v2);
    vertices.push_back(v3);
    indices.push_back(base + 0U);
    indices.push_back(base + 1U);
    indices.push_back(base + 2U);
    indices.push_back(base + 0U);
    indices.push_back(base + 2U);
    indices.push_back(base + 3U);
}

void Mesh3D::append_triangle(const Vertex3D& v0, const Vertex3D& v1, const Vertex3D& v2) {
    const u32 base = static_cast<u32>(vertices.size());
    vertices.push_back(v0);
    vertices.push_back(v1);
    vertices.push_back(v2);
    indices.push_back(base + 0U);
    indices.push_back(base + 1U);
    indices.push_back(base + 2U);
}

void Mesh3D::append_plane_xz(Vec3 center, Vec2 half_extents, Color color, Vec2 uv_scale) {
    const f32 x0 = center.x - half_extents.x;
    const f32 x1 = center.x + half_extents.x;
    const f32 z0 = center.z - half_extents.y;
    const f32 z1 = center.z + half_extents.y;
    const Vec3 up{0.0F, 1.0F, 0.0F};
    append_quad({{x0, center.y, z1}, up, {0.0F, uv_scale.y}, color},
                {{x1, center.y, z1}, up, {uv_scale.x, uv_scale.y}, color},
                {{x1, center.y, z0}, up, {uv_scale.x, 0.0F}, color},
                {{x0, center.y, z0}, up, {0.0F, 0.0F}, color});
}

void Mesh3D::append_subdivided_plane_xz(Vec3 min_corner, Vec2 size_xz, u32 tiles_x, u32 tiles_z,
                                        Color color, Vec2 uv_scale) {
    if (tiles_x == 0U || tiles_z == 0U || !std::isfinite(min_corner.x) ||
        !std::isfinite(min_corner.y) || !std::isfinite(min_corner.z) ||
        !std::isfinite(size_xz.x) || !std::isfinite(size_xz.y) || size_xz.x <= 0.0F ||
        size_xz.y <= 0.0F) {
        return;
    }
    const f32 safe_u_scale = std::isfinite(uv_scale.x) ? uv_scale.x : 1.0F;
    const f32 safe_v_scale = std::isfinite(uv_scale.y) ? uv_scale.y : 1.0F;
    const f32 dx = size_xz.x / static_cast<f32>(tiles_x);
    const f32 dz = size_xz.y / static_cast<f32>(tiles_z);
    const f32 du = safe_u_scale / static_cast<f32>(tiles_x);
    const f32 dv = safe_v_scale / static_cast<f32>(tiles_z);
    const Vec3 up{0.0F, 1.0F, 0.0F};

    const usize quad_count = static_cast<usize>(tiles_x) * static_cast<usize>(tiles_z);
    vertices.reserve(vertices.size() + quad_count * 4U);
    indices.reserve(indices.size() + quad_count * 6U);

    for (u32 tz = 0U; tz < tiles_z; ++tz) {
        const f32 z0 = min_corner.z + static_cast<f32>(tz) * dz;
        const f32 z1 = min_corner.z + static_cast<f32>(tz + 1U) * dz;
        const f32 v0 = static_cast<f32>(tz) * dv;
        const f32 v1 = static_cast<f32>(tz + 1U) * dv;
        for (u32 tx = 0U; tx < tiles_x; ++tx) {
            const f32 x0 = min_corner.x + static_cast<f32>(tx) * dx;
            const f32 x1 = min_corner.x + static_cast<f32>(tx + 1U) * dx;
            const f32 u0 = static_cast<f32>(tx) * du;
            const f32 u1 = static_cast<f32>(tx + 1U) * du;
            // CCW upward-facing quad (+Y normal).
            append_quad({{x0, min_corner.y, z0}, up, {u0, v0}, color},
                        {{x0, min_corner.y, z1}, up, {u0, v1}, color},
                        {{x1, min_corner.y, z1}, up, {u1, v1}, color},
                        {{x1, min_corner.y, z0}, up, {u1, v0}, color});
        }
    }
}

void Mesh3D::append_oriented_wall_xz(Vec2 a, Vec2 b, f32 half_thick, f32 y_bot, f32 y_top,
                                     Color side_col, Color top_col, bool include_caps,
                                     f32 uv_u_scale) {
    if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(b.x) || !std::isfinite(b.y) ||
        !std::isfinite(half_thick) || !std::isfinite(y_bot) || !std::isfinite(y_top) ||
        half_thick <= 0.0F || y_top <= y_bot) {
        return;
    }
    const Vec2 d = b - a;
    const f32 len = length(d);
    if (!std::isfinite(len) || len < 1.0e-4F) {
        return;
    }
    const Vec2 t = d / len;
    const Vec2 n{-t.y, t.x};

    const Vec2 aL = a - n * half_thick;
    const Vec2 aR = a + n * half_thick;
    const Vec2 bL = b - n * half_thick;
    const Vec2 bR = b + n * half_thick;

    const f32 safe_u_scale =
        (std::isfinite(uv_u_scale) && uv_u_scale > 0.0F) ? uv_u_scale : 0.5F;
    const f32 u1 = std::max(0.25F, len * safe_u_scale);

    // Top face (+Y, CCW from outside).
    const Vec3 up{0.0F, 1.0F, 0.0F};
    append_quad({{aL.x, y_top, aL.y}, up, {0.0F, 0.0F}, top_col},
                {{aR.x, y_top, aR.y}, up, {0.0F, 1.0F}, top_col},
                {{bR.x, y_top, bR.y}, up, {u1, 1.0F}, top_col},
                {{bL.x, y_top, bL.y}, up, {u1, 0.0F}, top_col});

    // Right face (+n, CCW from outside).
    const Vec3 nR{n.x, 0.0F, n.y};
    append_quad({{aR.x, y_bot, aR.y}, nR, {0.0F, 1.0F}, side_col},
                {{bR.x, y_bot, bR.y}, nR, {u1, 1.0F}, side_col},
                {{bR.x, y_top, bR.y}, nR, {u1, 0.0F}, side_col},
                {{aR.x, y_top, aR.y}, nR, {0.0F, 0.0F}, side_col});

    // Left face (-n, CCW from outside).
    const Vec3 nL{-n.x, 0.0F, -n.y};
    append_quad({{bL.x, y_bot, bL.y}, nL, {0.0F, 1.0F}, side_col},
                {{aL.x, y_bot, aL.y}, nL, {u1, 1.0F}, side_col},
                {{aL.x, y_top, aL.y}, nL, {u1, 0.0F}, side_col},
                {{bL.x, y_top, bL.y}, nL, {0.0F, 0.0F}, side_col});

    if (include_caps) {
        const Vec3 nA{-t.x, 0.0F, -t.y};
        append_quad({{aL.x, y_bot, aL.y}, nA, {0.0F, 1.0F}, side_col},
                    {{aR.x, y_bot, aR.y}, nA, {1.0F, 1.0F}, side_col},
                    {{aR.x, y_top, aR.y}, nA, {1.0F, 0.0F}, side_col},
                    {{aL.x, y_top, aL.y}, nA, {0.0F, 0.0F}, side_col});

        const Vec3 nB{t.x, 0.0F, t.y};
        append_quad({{bR.x, y_bot, bR.y}, nB, {0.0F, 1.0F}, side_col},
                    {{bL.x, y_bot, bL.y}, nB, {1.0F, 1.0F}, side_col},
                    {{bL.x, y_top, bL.y}, nB, {1.0F, 0.0F}, side_col},
                    {{bR.x, y_top, bR.y}, nB, {0.0F, 0.0F}, side_col});
    }
}

void Mesh3D::append_sloped_ribbon_quad(Vec2 aL, Vec2 aR, Vec2 bL, Vec2 bR, f32 y0, f32 y1,
                                       Color color, bool face_down) {
    if (!std::isfinite(aL.x) || !std::isfinite(aL.y) || !std::isfinite(aR.x) ||
        !std::isfinite(aR.y) || !std::isfinite(bL.x) || !std::isfinite(bL.y) ||
        !std::isfinite(bR.x) || !std::isfinite(bR.y) || !std::isfinite(y0) ||
        !std::isfinite(y1)) {
        return;
    }
    const Vec3 p_aL{aL.x, y0, aL.y};
    const Vec3 p_aR{aR.x, y0, aR.y};
    const Vec3 p_bR{bR.x, y1, bR.y};
    const Vec3 p_bL{bL.x, y1, bL.y};

    const Vec3 diag1 = p_bR - p_aL;
    const Vec3 diag2 = p_bL - p_aR;
    Vec3 normal = normalized(cross(diag1, diag2));
    if (length_sq(normal) < 1.0e-6F) {
        normal = Vec3{0.0F, 1.0F, 0.0F};
    }

    if (face_down) {
        normal = -normal;
        append_quad({p_bL, normal, {1.0F, 0.0F}, color},
                    {p_bR, normal, {1.0F, 1.0F}, color},
                    {p_aR, normal, {0.0F, 1.0F}, color},
                    {p_aL, normal, {0.0F, 0.0F}, color});
    } else {
        append_quad({p_aL, normal, {0.0F, 0.0F}, color},
                    {p_aR, normal, {0.0F, 1.0F}, color},
                    {p_bR, normal, {1.0F, 1.0F}, color},
                    {p_bL, normal, {1.0F, 0.0F}, color});
    }
}

void Mesh3D::append_box(Vec3 center, Vec3 half_extents, Color color, u8 face_mask, Vec2 uv_scale) {
    const f32 x0 = center.x - half_extents.x;
    const f32 x1 = center.x + half_extents.x;
    const f32 y0 = center.y - half_extents.y;
    const f32 y1 = center.y + half_extents.y;
    const f32 z0 = center.z - half_extents.z;
    const f32 z1 = center.z + half_extents.z;
    const f32 u1 = uv_scale.x;
    const f32 v1 = uv_scale.y;

    // All faces wound CCW when viewed from outside (+normal side).
    if ((face_mask & box_face::kPosY) != 0U) {
        const Vec3 n{0.0F, 1.0F, 0.0F};
        append_quad({{x0, y1, z1}, n, {0.0F, v1}, color},
                    {{x1, y1, z1}, n, {u1, v1}, color},
                    {{x1, y1, z0}, n, {u1, 0.0F}, color},
                    {{x0, y1, z0}, n, {0.0F, 0.0F}, color});
    }
    if ((face_mask & box_face::kNegY) != 0U) {
        const Vec3 n{0.0F, -1.0F, 0.0F};
        append_quad({{x0, y0, z0}, n, {0.0F, 0.0F}, color},
                    {{x1, y0, z0}, n, {u1, 0.0F}, color},
                    {{x1, y0, z1}, n, {u1, v1}, color},
                    {{x0, y0, z1}, n, {0.0F, v1}, color});
    }
    if ((face_mask & box_face::kPosZ) != 0U) {
        const Vec3 n{0.0F, 0.0F, 1.0F};
        append_quad({{x0, y0, z1}, n, {0.0F, v1}, color},
                    {{x1, y0, z1}, n, {u1, v1}, color},
                    {{x1, y1, z1}, n, {u1, 0.0F}, color},
                    {{x0, y1, z1}, n, {0.0F, 0.0F}, color});
    }
    if ((face_mask & box_face::kNegZ) != 0U) {
        const Vec3 n{0.0F, 0.0F, -1.0F};
        append_quad({{x1, y0, z0}, n, {0.0F, v1}, color},
                    {{x0, y0, z0}, n, {u1, v1}, color},
                    {{x0, y1, z0}, n, {u1, 0.0F}, color},
                    {{x1, y1, z0}, n, {0.0F, 0.0F}, color});
    }
    if ((face_mask & box_face::kPosX) != 0U) {
        const Vec3 n{1.0F, 0.0F, 0.0F};
        append_quad({{x1, y0, z1}, n, {0.0F, v1}, color},
                    {{x1, y0, z0}, n, {u1, v1}, color},
                    {{x1, y1, z0}, n, {u1, 0.0F}, color},
                    {{x1, y1, z1}, n, {0.0F, 0.0F}, color});
    }
    if ((face_mask & box_face::kNegX) != 0U) {
        const Vec3 n{-1.0F, 0.0F, 0.0F};
        append_quad({{x0, y0, z0}, n, {0.0F, v1}, color},
                    {{x0, y0, z1}, n, {u1, v1}, color},
                    {{x0, y1, z1}, n, {u1, 0.0F}, color},
                    {{x0, y1, z0}, n, {0.0F, 0.0F}, color});
    }
}

void Mesh3D::append_tapered_box(Vec3 center, Vec3 bottom_half, Vec3 top_half, f32 half_height,
                                Color color, u8 face_mask) {
    const f32 y0 = center.y - half_height;
    const f32 y1 = center.y + half_height;

    const Vec3 b00{center.x - bottom_half.x, y0, center.z - bottom_half.z};
    const Vec3 b10{center.x + bottom_half.x, y0, center.z - bottom_half.z};
    const Vec3 b11{center.x + bottom_half.x, y0, center.z + bottom_half.z};
    const Vec3 b01{center.x - bottom_half.x, y0, center.z + bottom_half.z};

    const Vec3 t00{center.x - top_half.x, y1, center.z - top_half.z};
    const Vec3 t10{center.x + top_half.x, y1, center.z - top_half.z};
    const Vec3 t11{center.x + top_half.x, y1, center.z + top_half.z};
    const Vec3 t01{center.x - top_half.x, y1, center.z + top_half.z};

    const auto emit_face = [&](Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3) {
        const Vec3 n = normalized(cross(p1 - p0, p2 - p0));
        append_quad({p0, n, {0.0F, 1.0F}, color},
                    {p1, n, {1.0F, 1.0F}, color},
                    {p2, n, {1.0F, 0.0F}, color},
                    {p3, n, {0.0F, 0.0F}, color});
    };

    if ((face_mask & box_face::kPosY) != 0U) {
        emit_face(t01, t11, t10, t00);
    }
    if ((face_mask & box_face::kNegY) != 0U) {
        emit_face(b00, b10, b11, b01);
    }
    if ((face_mask & box_face::kPosZ) != 0U) {
        emit_face(b01, b11, t11, t01);
    }
    if ((face_mask & box_face::kNegZ) != 0U) {
        emit_face(b10, b00, t00, t10);
    }
    if ((face_mask & box_face::kPosX) != 0U) {
        emit_face(b11, b10, t10, t11);
    }
    if ((face_mask & box_face::kNegX) != 0U) {
        emit_face(b00, b01, t01, t00);
    }
}

void Mesh3D::append_cylinder(Vec3 center, f32 radius, f32 height, u32 segments, Color color,
                             bool cap_top, bool cap_bottom) {
    const u32 segs = std::max(3U, segments);
    const f32 y0 = center.y - height * 0.5F;
    const f32 y1 = center.y + height * 0.5F;
    const f32 step = kTwoPi / static_cast<f32>(segs);

    for (u32 i = 0U; i < segs; ++i) {
        const f32 a0 = static_cast<f32>(i) * step;
        const f32 a1 = static_cast<f32>(i + 1U) * step;
        const f32 c0 = std::cos(a0);
        const f32 s0 = std::sin(a0);
        const f32 c1 = std::cos(a1);
        const f32 s1 = std::sin(a1);

        const Vec3 p00{center.x + c0 * radius, y0, center.z + s0 * radius};
        const Vec3 p10{center.x + c1 * radius, y0, center.z + s1 * radius};
        const Vec3 p11{center.x + c1 * radius, y1, center.z + s1 * radius};
        const Vec3 p01{center.x + c0 * radius, y1, center.z + s0 * radius};

        const Vec3 n0{c0, 0.0F, s0};
        const Vec3 n1{c1, 0.0F, s1};
        const f32 u0 = static_cast<f32>(i) / static_cast<f32>(segs);
        const f32 u1 = static_cast<f32>(i + 1U) / static_cast<f32>(segs);

        // CCW viewed from outside (angle increases from +X toward +Z, which is clockwise from +Y,
        // so outward CCW order is p10 -> p00 -> p01 -> p11).
        append_quad({p10, n1, {u1, 1.0F}, color},
                    {p00, n0, {u0, 1.0F}, color},
                    {p01, n0, {u0, 0.0F}, color},
                    {p11, n1, {u1, 0.0F}, color});

        if (cap_top) {
            const Vec3 tn{0.0F, 1.0F, 0.0F};
            append_triangle({{center.x, y1, center.z}, tn, {0.5F, 0.5F}, color},
                            {p11, tn, {0.5F + c1 * 0.5F, 0.5F + s1 * 0.5F}, color},
                            {p01, tn, {0.5F + c0 * 0.5F, 0.5F + s0 * 0.5F}, color});
        }
        if (cap_bottom) {
            const Vec3 bn{0.0F, -1.0F, 0.0F};
            append_triangle({{center.x, y0, center.z}, bn, {0.5F, 0.5F}, color},
                            {p00, bn, {0.5F + c0 * 0.5F, 0.5F + s0 * 0.5F}, color},
                            {p10, bn, {0.5F + c1 * 0.5F, 0.5F + s1 * 0.5F}, color});
        }
    }
}

void Mesh3D::append_cylinder_axis(Vec3 center, f32 radius, f32 length, u32 segments, Axis3D axis,
                                  Color color, bool cap_pos, bool cap_neg) {
    if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z) ||
        !std::isfinite(radius) || !std::isfinite(length) || radius <= 0.0F || length <= 0.0F) {
        return;
    }
    const u32 segs = std::max(3U, segments);
    const f32 half_len = length * 0.5F;
    const f32 step = kTwoPi / static_cast<f32>(segs);

    // Right-handed orthonormal basis (u_ax, v_ax, a_ax) with cross(u_ax, v_ax) == a_ax.
    Vec3 u_ax{0.0F, 0.0F, 1.0F};
    Vec3 v_ax{1.0F, 0.0F, 0.0F};
    Vec3 a_ax{0.0F, 1.0F, 0.0F};
    if (axis == Axis3D::X) {
        u_ax = Vec3{0.0F, 1.0F, 0.0F};
        v_ax = Vec3{0.0F, 0.0F, 1.0F};
        a_ax = Vec3{1.0F, 0.0F, 0.0F};
    } else if (axis == Axis3D::Z) {
        u_ax = Vec3{1.0F, 0.0F, 0.0F};
        v_ax = Vec3{0.0F, 1.0F, 0.0F};
        a_ax = Vec3{0.0F, 0.0F, 1.0F};
    }

    const Vec3 neg_center = center - a_ax * half_len;
    const Vec3 pos_center = center + a_ax * half_len;
    const Vec3 neg_n = -a_ax;

    for (u32 i = 0U; i < segs; ++i) {
        const f32 a0 = static_cast<f32>(i) * step;
        const f32 a1 = static_cast<f32>(i + 1U) * step;
        const f32 c0 = std::cos(a0);
        const f32 s0 = std::sin(a0);
        const f32 c1 = std::cos(a1);
        const f32 s1 = std::sin(a1);

        const Vec3 n0 = u_ax * c0 + v_ax * s0;
        const Vec3 n1 = u_ax * c1 + v_ax * s1;
        const Vec3 p00 = neg_center + n0 * radius;
        const Vec3 p10 = neg_center + n1 * radius;
        const Vec3 p11 = pos_center + n1 * radius;
        const Vec3 p01 = pos_center + n0 * radius;

        const f32 u0 = static_cast<f32>(i) / static_cast<f32>(segs);
        const f32 u1 = static_cast<f32>(i + 1U) / static_cast<f32>(segs);

        // Because cross(u_ax, v_ax) == a_ax, p00 -> p10 -> p11 -> p01 is CCW outward.
        append_quad({p00, n0, {u0, 1.0F}, color},
                    {p10, n1, {u1, 1.0F}, color},
                    {p11, n1, {u1, 0.0F}, color},
                    {p01, n0, {u0, 0.0F}, color});

        if (cap_pos) {
            append_triangle({pos_center, a_ax, {0.5F, 0.5F}, color},
                            {p01, a_ax, {0.5F + c0 * 0.5F, 0.5F + s0 * 0.5F}, color},
                            {p11, a_ax, {0.5F + c1 * 0.5F, 0.5F + s1 * 0.5F}, color});
        }
        if (cap_neg) {
            append_triangle({neg_center, neg_n, {0.5F, 0.5F}, color},
                            {p10, neg_n, {0.5F + c1 * 0.5F, 0.5F + s1 * 0.5F}, color},
                            {p00, neg_n, {0.5F + c0 * 0.5F, 0.5F + s0 * 0.5F}, color});
        }
    }
}

void Mesh3D::append_octahedron(Vec3 center, Vec3 radii, Color color) {
    const Vec3 top{center.x, center.y + radii.y, center.z};
    const Vec3 bot{center.x, center.y - radii.y, center.z};
    const Vec3 px{center.x + radii.x, center.y, center.z};
    const Vec3 nx{center.x - radii.x, center.y, center.z};
    const Vec3 pz{center.x, center.y, center.z + radii.z};
    const Vec3 nz{center.x, center.y, center.z - radii.z};

    const auto emit_tri = [&](Vec3 a, Vec3 b, Vec3 c) {
        const Vec3 n = normalized(cross(b - a, c - a));
        append_triangle({a, n, {0.5F, 0.0F}, color},
                        {b, n, {0.0F, 1.0F}, color},
                        {c, n, {1.0F, 1.0F}, color});
    };

    // Upper 4 faces (CCW from outside)
    emit_tri(top, nx, pz);
    emit_tri(top, pz, px);
    emit_tri(top, px, nz);
    emit_tri(top, nz, nx);
    // Lower 4 faces (CCW from outside)
    emit_tri(bot, pz, nx);
    emit_tri(bot, px, pz);
    emit_tri(bot, nz, px);
    emit_tri(bot, nx, nz);
}

void Mesh3D::append_cone(Vec3 base_center, f32 radius, f32 height, i32 segments, Color color,
                         bool cap_base) {
    if (!std::isfinite(radius) || !std::isfinite(height) || radius <= 0.0F || height <= 0.0F) {
        return;
    }
    const u32 segs = static_cast<u32>(std::max(3, segments));
    const Vec3 apex{base_center.x, base_center.y + height, base_center.z};
    const f32 step = kTwoPi / static_cast<f32>(segs);

    for (u32 i = 0U; i < segs; ++i) {
        const f32 a0 = static_cast<f32>(i) * step;
        const f32 a1 = static_cast<f32>(i + 1U) * step;
        const f32 am = (a0 + a1) * 0.5F;
        const f32 c0 = std::cos(a0);
        const f32 s0 = std::sin(a0);
        const f32 c1 = std::cos(a1);
        const f32 s1 = std::sin(a1);

        const Vec3 p0{base_center.x + c0 * radius, base_center.y, base_center.z + s0 * radius};
        const Vec3 p1{base_center.x + c1 * radius, base_center.y, base_center.z + s1 * radius};
        const Vec3 n0 = normalized(Vec3{c0 * height, radius, s0 * height});
        const Vec3 n1 = normalized(Vec3{c1 * height, radius, s1 * height});
        const Vec3 na = normalized(Vec3{std::cos(am) * height, radius, std::sin(am) * height});

        const f32 u0 = static_cast<f32>(i) / static_cast<f32>(segs);
        const f32 u1 = static_cast<f32>(i + 1U) / static_cast<f32>(segs);
        const f32 um = (u0 + u1) * 0.5F;

        // CCW viewed from outside: p1 -> p0 -> apex.
        append_triangle({p1, n1, {u1, 1.0F}, color},
                        {p0, n0, {u0, 1.0F}, color},
                        {apex, na, {um, 0.0F}, color});

        if (cap_base) {
            const Vec3 bn{0.0F, -1.0F, 0.0F};
            append_triangle({base_center, bn, {0.5F, 0.5F}, color},
                            {p0, bn, {0.5F + c0 * 0.5F, 0.5F + s0 * 0.5F}, color},
                            {p1, bn, {0.5F + c1 * 0.5F, 0.5F + s1 * 0.5F}, color});
        }
    }
}

void Mesh3D::append_ring_xz(Vec3 center, f32 inner_radius, f32 outer_radius, i32 segments,
                            Color color) {
    if (!std::isfinite(inner_radius) || !std::isfinite(outer_radius) || inner_radius < 0.0F ||
        outer_radius <= inner_radius) {
        return;
    }
    const u32 segs = static_cast<u32>(std::max(3, segments));
    const f32 step = kTwoPi / static_cast<f32>(segs);
    const Vec3 up{0.0F, 1.0F, 0.0F};

    for (u32 i = 0U; i < segs; ++i) {
        const f32 a0 = static_cast<f32>(i) * step;
        const f32 a1 = static_cast<f32>(i + 1U) * step;
        const f32 c0 = std::cos(a0);
        const f32 s0 = std::sin(a0);
        const f32 c1 = std::cos(a1);
        const f32 s1 = std::sin(a1);

        const Vec3 in0{center.x + c0 * inner_radius, center.y, center.z + s0 * inner_radius};
        const Vec3 in1{center.x + c1 * inner_radius, center.y, center.z + s1 * inner_radius};
        const Vec3 out1{center.x + c1 * outer_radius, center.y, center.z + s1 * outer_radius};
        const Vec3 out0{center.x + c0 * outer_radius, center.y, center.z + s0 * outer_radius};

        const f32 u0 = static_cast<f32>(i) / static_cast<f32>(segs);
        const f32 u1 = static_cast<f32>(i + 1U) / static_cast<f32>(segs);

        // CCW viewed from +Y: in0 -> in1 -> out1 -> out0.
        append_quad({in0, up, {u0, 0.0F}, color},
                    {in1, up, {u1, 0.0F}, color},
                    {out1, up, {u1, 1.0F}, color},
                    {out0, up, {u0, 1.0F}, color});
    }
}

void Mesh3D::append_sphere(Vec3 center, f32 radius, i32 stacks, i32 slices, Color color) {
    if (!std::isfinite(radius) || radius <= 0.0F) {
        return;
    }
    const u32 st_count = static_cast<u32>(std::max(2, stacks));
    const u32 sl_count = static_cast<u32>(std::max(3, slices));

    const auto make_vert = [&](f32 phi, f32 theta, f32 u, f32 v) -> Vertex3D {
        const f32 sin_p = std::sin(phi);
        const f32 cos_p = std::cos(phi);
        const f32 nx = sin_p * std::cos(theta);
        const f32 ny = cos_p;
        const f32 nz = sin_p * std::sin(theta);
        return Vertex3D{
            .position = {center.x + nx * radius, center.y + ny * radius, center.z + nz * radius},
            .normal = {nx, ny, nz},
            .uv = {u, v},
            .color = color,
        };
    };

    for (u32 st = 0U; st < st_count; ++st) {
        const f32 v0 = static_cast<f32>(st) / static_cast<f32>(st_count);
        const f32 v1 = static_cast<f32>(st + 1U) / static_cast<f32>(st_count);
        const f32 phi0 = v0 * kPi;
        const f32 phi1 = v1 * kPi;

        for (u32 sl = 0U; sl < sl_count; ++sl) {
            const f32 u0 = static_cast<f32>(sl) / static_cast<f32>(sl_count);
            const f32 u1 = static_cast<f32>(sl + 1U) / static_cast<f32>(sl_count);
            const f32 theta0 = u0 * kTwoPi;
            const f32 theta1 = u1 * kTwoPi;

            const Vertex3D p00 = make_vert(phi0, theta0, u0, v0);
            const Vertex3D p01 = make_vert(phi0, theta1, u1, v0);
            const Vertex3D p10 = make_vert(phi1, theta0, u0, v1);
            const Vertex3D p11 = make_vert(phi1, theta1, u1, v1);

            if (st == 0U) {
                append_triangle(p11, p10, p00);
            } else if (st + 1U == st_count) {
                append_triangle(p10, p00, p01);
            } else {
                append_quad(p11, p10, p00, p01);
            }
        }
    }
}

void Mesh3D::append_mesh(const Mesh3D& other, const Mat4& transform) {
    if (other.vertices.empty() || other.indices.empty()) {
        return;
    }

    const usize src_vert_count = other.vertices.size();
    const usize src_idx_count = other.indices.size();
    const u32 base_vert = static_cast<u32>(vertices.size());

    // Reserve ahead of iteration so self-append (`mesh.append_mesh(mesh, tf)`) remains safe.
    vertices.reserve(vertices.size() + src_vert_count);
    indices.reserve(indices.size() + src_idx_count);

    const Mat3 normal_mat = compute_normal_matrix(transform);
    const f32 det =
        transform.elements[0] * (transform.elements[5] * transform.elements[10] -
                                 transform.elements[6] * transform.elements[9]) -
        transform.elements[4] * (transform.elements[1] * transform.elements[10] -
                                 transform.elements[2] * transform.elements[9]) +
        transform.elements[8] * (transform.elements[1] * transform.elements[6] -
                                 transform.elements[2] * transform.elements[5]);
    const bool flip_winding = det < 0.0F;

    for (usize i = 0U; i < src_vert_count; ++i) {
        const Vertex3D v = other.vertices[i];
        Vec3 tn = normalized(mul_mat3(normal_mat, v.normal));
        if (!(length_sq(tn) > 1.0e-8F)) {
            tn = Vec3{0.0F, 1.0F, 0.0F};
        }
        vertices.push_back(Vertex3D{
            .position = transform_point(transform, v.position),
            .normal = tn,
            .uv = v.uv,
            .color = v.color,
        });
    }

    if (flip_winding) {
        const usize tri_count = src_idx_count / 3U;
        for (usize t = 0U; t < tri_count; ++t) {
            const u32 i0 = other.indices[t * 3U + 0U];
            const u32 i1 = other.indices[t * 3U + 1U];
            const u32 i2 = other.indices[t * 3U + 2U];
            indices.push_back(base_vert + i0);
            indices.push_back(base_vert + i2);
            indices.push_back(base_vert + i1);
        }
    } else {
        for (usize i = 0U; i < src_idx_count; ++i) {
            indices.push_back(base_vert + other.indices[i]);
        }
    }
}

bool Camera3D::project_to_screen(Vec3 world_pos, u32 viewport_w, u32 viewport_h, Vec2& out_screen,
                                 f32* out_depth) const noexcept {
    if (viewport_w == 0U || viewport_h == 0U) {
        return false;
    }
    const f32 aspect = static_cast<f32>(viewport_w) / static_cast<f32>(viewport_h);
    const Vec4 clip = view_projection(aspect) * Vec4{world_pos.x, world_pos.y, world_pos.z, 1.0F};
    if (clip.w <= 1.0e-5F || clip.z < -clip.w) {
        return false;
    }
    const f32 inv_w = 1.0F / clip.w;
    const f32 ndc_x = clip.x * inv_w;
    const f32 ndc_y = clip.y * inv_w;
    const f32 ndc_z = clip.z * inv_w;

    out_screen.x = (ndc_x * 0.5F + 0.5F) * static_cast<f32>(viewport_w);
    out_screen.y = (0.5F - ndc_y * 0.5F) * static_cast<f32>(viewport_h);
    if (out_depth != nullptr) {
        *out_depth = ndc_z * 0.5F + 0.5F;
    }
    return true;
}

Rasterizer3D::Rasterizer3D(u32 width, u32 height) {
    resize(width, height);
}

void Rasterizer3D::resize(u32 width, u32 height) {
    width_ = width;
    height_ = height;
    color_buffer_ = PixelBuffer(width, height, Color{0U, 0U, 0U, 255U});
    depth_buffer_.assign(static_cast<usize>(width) * static_cast<usize>(height), 1.0F);
    set_camera(camera_);
}

void Rasterizer3D::clear(Color bg_color) noexcept {
    bg_color.a = 255U;
    color_buffer_.clear(bg_color);
    std::fill(depth_buffer_.begin(), depth_buffer_.end(), 1.0F);
    stats_ = {};
}

void Rasterizer3D::clear_vertical_gradient(Color top_color, Color bottom_color) noexcept {
    if (width_ > 0U && height_ > 0U) {
        u8* dst = color_buffer_.data();
        const f32 denom = height_ > 1U ? static_cast<f32>(height_ - 1U) : 1.0F;
        for (u32 y = 0U; y < height_; ++y) {
            const f32 t = static_cast<f32>(y) / denom;
            const u8 r = clamp_u8(static_cast<f32>(top_color.r) +
                                  (static_cast<f32>(bottom_color.r) - static_cast<f32>(top_color.r)) * t);
            const u8 g = clamp_u8(static_cast<f32>(top_color.g) +
                                  (static_cast<f32>(bottom_color.g) - static_cast<f32>(top_color.g)) * t);
            const u8 b = clamp_u8(static_cast<f32>(top_color.b) +
                                  (static_cast<f32>(bottom_color.b) - static_cast<f32>(top_color.b)) * t);
            usize row_idx = static_cast<usize>(y) * static_cast<usize>(width_) * 4U;
            for (u32 x = 0U; x < width_; ++x) {
                dst[row_idx + 0U] = r;
                dst[row_idx + 1U] = g;
                dst[row_idx + 2U] = b;
                dst[row_idx + 3U] = 255U;
                row_idx += 4U;
            }
        }
    }
    std::fill(depth_buffer_.begin(), depth_buffer_.end(), 1.0F);
    stats_ = {};
}

void Rasterizer3D::apply_atmosphere(const Atmosphere3D& atmosphere) noexcept {
    set_light(atmosphere.light);
    clear_vertical_gradient(atmosphere.sky_top, atmosphere.sky_bottom);
}

void Rasterizer3D::set_camera(const Camera3D& camera) noexcept {
    camera_ = camera;
    if (width_ > 0U && height_ > 0U) {
        const f32 aspect = static_cast<f32>(width_) / static_cast<f32>(height_);
        view_proj_ = camera_.view_projection(aspect);
    }
}

void Rasterizer3D::set_light(const DirectionalLight3D& light) noexcept {
    light_ = light;
    light_dir_norm_ = normalized(light.direction);
    if (length_sq(light_dir_norm_) <= 1.0e-6F) {
        light_dir_norm_ = Vec3{0.0F, 1.0F, 0.0F};
    }
}

void Rasterizer3D::clear_point_lights() noexcept {
    point_light_count_ = 0U;
}

bool Rasterizer3D::add_point_light(const PointLight3D& light) noexcept {
    if (point_light_count_ >= kMaxPointLights) {
        return false;
    }
    if (!std::isfinite(light.position.x) || !std::isfinite(light.position.y) ||
        !std::isfinite(light.position.z) || !std::isfinite(light.radius) ||
        !std::isfinite(light.intensity) || light.radius <= 1.0e-4F || light.intensity <= 0.0F) {
        return false;
    }
    point_lights_[point_light_count_++] = light;
    return true;
}

void Rasterizer3D::draw_mesh(const Mesh3D& mesh, const DrawParams3D& params) {
    if (width_ == 0U || height_ == 0U || mesh.vertices.empty() || mesh.indices.size() < 3U) {
        return;
    }

    const Mat4 mvp = view_proj_ * params.model;
    const Mat3 normal_mat = compute_normal_matrix(params.model);
    const f32 tint_r = static_cast<f32>(params.tint.r) * (1.0F / 255.0F);
    const f32 tint_g = static_cast<f32>(params.tint.g) * (1.0F / 255.0F);
    const f32 tint_b = static_cast<f32>(params.tint.b) * (1.0F / 255.0F);

    const Vec3 sun_rgb{
        static_cast<f32>(light_.sun_color.r) * (1.0F / 255.0F),
        static_cast<f32>(light_.sun_color.g) * (1.0F / 255.0F),
        static_cast<f32>(light_.sun_color.b) * (1.0F / 255.0F),
    };
    const Vec3 sky_rgb{
        static_cast<f32>(light_.sky_ambient.r) * (1.0F / 255.0F),
        static_cast<f32>(light_.sky_ambient.g) * (1.0F / 255.0F),
        static_cast<f32>(light_.sky_ambient.b) * (1.0F / 255.0F),
    };
    const Vec3 gnd_rgb{
        static_cast<f32>(light_.ground_ambient.r) * (1.0F / 255.0F),
        static_cast<f32>(light_.ground_ambient.g) * (1.0F / 255.0F),
        static_cast<f32>(light_.ground_ambient.b) * (1.0F / 255.0F),
    };

    const f32 safe_emissive =
        (std::isfinite(params.emissive) && params.emissive > 0.0F) ? params.emissive : 0.0F;
    const f32 safe_rim =
        (std::isfinite(params.rim_strength) && params.rim_strength > 0.0F) ? params.rim_strength
                                                                          : 0.0F;
    const Vec3 rim_rgb{
        static_cast<f32>(params.rim_color.r),
        static_cast<f32>(params.rim_color.g),
        static_cast<f32>(params.rim_color.b),
    };

    struct ActivePointLight {
        Vec3 position{};
        Vec3 rgb{};
        f32 radius_sq{0.0F};
        f32 inv_radius{0.0F};
        f32 intensity{0.0F};
    };
    std::array<ActivePointLight, kMaxPointLights> active_lights{};
    const usize active_light_count = params.unlit ? 0U : point_light_count_;
    for (usize li = 0U; li < active_light_count; ++li) {
        const PointLight3D& pl = point_lights_[li];
        active_lights[li] = ActivePointLight{
            .position = pl.position,
            .rgb = {static_cast<f32>(pl.color.r) * (1.0F / 255.0F),
                    static_cast<f32>(pl.color.g) * (1.0F / 255.0F),
                    static_cast<f32>(pl.color.b) * (1.0F / 255.0F)},
            .radius_sq = pl.radius * pl.radius,
            .inv_radius = 1.0F / pl.radius,
            .intensity = pl.intensity,
        };
    }

    const f32 fog_span = std::max(1.0e-3F, light_.fog_end - light_.fog_start);

    transformed_verts_.resize(mesh.vertices.size());
    for (usize i = 0U; i < mesh.vertices.size(); ++i) {
        const Vertex3D& v = mesh.vertices[i];
        ClipVertex& out = transformed_verts_[i];
        out.clip = mvp * Vec4{v.position.x, v.position.y, v.position.z, 1.0F};
        out.uv = v.uv;

        const Vec3 base_rgb{
            static_cast<f32>(v.color.r) * tint_r,
            static_cast<f32>(v.color.g) * tint_g,
            static_cast<f32>(v.color.b) * tint_b,
        };

        if (params.unlit) {
            out.light_rgb = base_rgb;
            out.fog_factor = 0.0F;
        } else {
            const Vec3 world_pos = transform_point(params.model, v.position);
            const Vec3 world_n = normalized(mul_mat3(normal_mat, v.normal));

            const f32 hemi_t = std::clamp(world_n.y * 0.5F + 0.5F, 0.0F, 1.0F);
            const Vec3 amb_rgb = lerp(gnd_rgb, sky_rgb, hemi_t) * light_.ambient_strength;
            const f32 ndotl = std::max(0.0F, dot(world_n, light_dir_norm_));
            Vec3 lit = amb_rgb + sun_rgb * (ndotl * light_.diffuse_strength);

            const bool need_view =
                (params.specular_strength > 0.0F && ndotl > 0.0F) || safe_rim > 0.0F;
            const Vec3 view_dir = need_view ? normalized(camera_.eye - world_pos) : Vec3{};

            if (params.specular_strength > 0.0F && ndotl > 0.0F) {
                const Vec3 half_v = normalized(light_dir_norm_ + view_dir);
                const f32 ndoth = std::max(0.0F, dot(world_n, half_v));
                const f32 spec = std::pow(ndoth, params.shininess) * params.specular_strength;
                lit += sun_rgb * spec;
            }

            for (usize li = 0U; li < active_light_count; ++li) {
                const ActivePointLight& pl = active_lights[li];
                const Vec3 to_light = pl.position - world_pos;
                const f32 dist_sq = length_sq(to_light);
                if (dist_sq < pl.radius_sq) {
                    const f32 dist = std::sqrt(dist_sq);
                    const f32 norm_d = dist * pl.inv_radius;
                    const f32 atten = (1.0F - norm_d) * (1.0F - norm_d);
                    const f32 p_ndotl =
                        (dist > 1.0e-5F)
                            ? std::max(0.0F, dot(world_n, to_light * (1.0F / dist)))
                            : 1.0F;
                    lit += pl.rgb * (p_ndotl * atten * pl.intensity);
                }
            }

            Vec3 final_rgb{
                base_rgb.x * (lit.x + safe_emissive),
                base_rgb.y * (lit.y + safe_emissive),
                base_rgb.z * (lit.z + safe_emissive),
            };

            if (safe_rim > 0.0F && length_sq(world_n) > 1.0e-6F &&
                length_sq(view_dir) > 1.0e-6F) {
                const f32 ndotv = std::max(0.0F, dot(world_n, view_dir));
                const f32 rim = std::pow(std::max(0.0F, 1.0F - ndotv), 2.5F) * safe_rim;
                final_rgb += rim_rgb * rim;
            }

            out.light_rgb = Vec3{
                std::clamp(final_rgb.x, 0.0F, 255.0F),
                std::clamp(final_rgb.y, 0.0F, 255.0F),
                std::clamp(final_rgb.z, 0.0F, 255.0F),
            };

            if (light_.enable_fog) {
                const f32 cam_dist = distance(world_pos, camera_.eye);
                out.fog_factor = std::clamp((cam_dist - light_.fog_start) / fog_span, 0.0F, 0.85F);
            } else {
                out.fog_factor = 0.0F;
            }
        }
    }

    const auto lerp_clip = [](const ClipVertex& a, const ClipVertex& b, f32 t) -> ClipVertex {
        return ClipVertex{
            .clip = lerp(a.clip, b.clip, t),
            .light_rgb = lerp(a.light_rgb, b.light_rgb, t),
            .uv = lerp(a.uv, b.uv, t),
            .fog_factor = a.fog_factor + (b.fog_factor - a.fog_factor) * t,
        };
    };

    const usize tri_count = mesh.indices.size() / 3U;
    stats_.triangles_submitted += static_cast<u32>(tri_count);

    for (usize t = 0U; t < tri_count; ++t) {
        const u32 i0 = mesh.indices[t * 3U + 0U];
        const u32 i1 = mesh.indices[t * 3U + 1U];
        const u32 i2 = mesh.indices[t * 3U + 2U];
        if (i0 >= transformed_verts_.size() || i1 >= transformed_verts_.size() ||
            i2 >= transformed_verts_.size()) {
            continue;
        }

        const ClipVertex& a = transformed_verts_[i0];
        const ClipVertex& b = transformed_verts_[i1];
        const ClipVertex& c = transformed_verts_[i2];

        // Near-plane clipping status: keep vertices with d = z_clip + w_clip >= 0 and w > 0.
        const f32 d0 = a.clip.z + a.clip.w;
        const f32 d1 = b.clip.z + b.clip.w;
        const f32 d2 = c.clip.z + c.clip.w;
        const bool in0 = d0 >= 0.0F && a.clip.w > 1.0e-5F;
        const bool in1 = d1 >= 0.0F && b.clip.w > 1.0e-5F;
        const bool in2 = d2 >= 0.0F && c.clip.w > 1.0e-5F;

        if (!in0 && !in1 && !in2) {
            continue;
        }

        if (in0 && in1 && in2) {
            // Safe to run clip-space frustum reject now that all three vertices have w > 0.
            if ((a.clip.x < -a.clip.w && b.clip.x < -b.clip.w && c.clip.x < -c.clip.w) ||
                (a.clip.x > a.clip.w && b.clip.x > b.clip.w && c.clip.x > c.clip.w) ||
                (a.clip.y < -a.clip.w && b.clip.y < -b.clip.w && c.clip.y < -c.clip.w) ||
                (a.clip.y > a.clip.w && b.clip.y > b.clip.w && c.clip.y > c.clip.w) ||
                (a.clip.z > a.clip.w && b.clip.z > b.clip.w && c.clip.z > c.clip.w)) {
                continue;
            }
            rasterize_clipped_triangle(a, b, c, params);
        } else {
            // Sutherland-Hodgman clip against near plane (produces 3 or 4 vertices).
            std::array<ClipVertex, 3> poly_in = {a, b, c};
            std::array<f32, 3> dists = {d0, d1, d2};
            std::array<bool, 3> inside = {in0, in1, in2};
            std::array<ClipVertex, 4> poly_out{};
            u32 out_count = 0U;

            for (u32 e = 0U; e < 3U; ++e) {
                const u32 next = (e + 1U) % 3U;
                if (inside[e]) {
                    poly_out[out_count++] = poly_in[e];
                }
                if (inside[e] != inside[next]) {
                    const f32 denom = dists[e] - dists[next];
                    const f32 frac = std::abs(denom) > 1.0e-6F ? (dists[e] / denom) : 0.5F;
                    poly_out[out_count++] = lerp_clip(poly_in[e], poly_in[next], frac);
                }
            }

            if (out_count >= 3U) {
                rasterize_clipped_triangle(poly_out[0], poly_out[1], poly_out[2], params);
            }
            if (out_count == 4U) {
                rasterize_clipped_triangle(poly_out[0], poly_out[2], poly_out[3], params);
            }
        }
    }
}

void Rasterizer3D::rasterize_clipped_triangle(const ClipVertex& v0, const ClipVertex& v1,
                                              const ClipVertex& v2,
                                              const DrawParams3D& params) noexcept {
    if (v0.clip.w <= 1.0e-5F || v1.clip.w <= 1.0e-5F || v2.clip.w <= 1.0e-5F) {
        return;
    }

    const f32 inv_w0 = 1.0F / v0.clip.w;
    const f32 inv_w1 = 1.0F / v1.clip.w;
    const f32 inv_w2 = 1.0F / v2.clip.w;

    const f32 fw = static_cast<f32>(width_);
    const f32 fh = static_cast<f32>(height_);

    const f32 sx0 = (v0.clip.x * inv_w0 * 0.5F + 0.5F) * fw;
    const f32 sy0 = (0.5F - v0.clip.y * inv_w0 * 0.5F) * fh;
    const f32 sz0 = v0.clip.z * inv_w0 * 0.5F + 0.5F;

    const f32 sx1 = (v1.clip.x * inv_w1 * 0.5F + 0.5F) * fw;
    const f32 sy1 = (0.5F - v1.clip.y * inv_w1 * 0.5F) * fh;
    const f32 sz1 = v1.clip.z * inv_w1 * 0.5F + 0.5F;

    const f32 sx2 = (v2.clip.x * inv_w2 * 0.5F + 0.5F) * fw;
    const f32 sy2 = (0.5F - v2.clip.y * inv_w2 * 0.5F) * fh;
    const f32 sz2 = v2.clip.z * inv_w2 * 0.5F + 0.5F;

    // Front-facing CCW triangles in Y-up NDC map to positive signed area in Y-down screen space.
    f32 area = edge_func(sx0, sy0, sx1, sy1, sx2, sy2);
    if (std::abs(area) < 1.0e-4F) {
        return;
    }

    const ClipVertex* p0 = &v0;
    const ClipVertex* p1 = &v1;
    const ClipVertex* p2 = &v2;
    f32 x0 = sx0, y0 = sy0, z0 = sz0, w0 = inv_w0;
    f32 x1 = sx1, y1 = sy1, z1 = sz1, w1 = inv_w1;
    f32 x2 = sx2, y2 = sy2, z2 = sz2, w2 = inv_w2;

    if (area < 0.0F) {
        if (!params.double_sided) {
            return;
        }
        std::swap(p1, p2);
        std::swap(x1, x2);
        std::swap(y1, y2);
        std::swap(z1, z2);
        std::swap(w1, w2);
        area = -area;
    }

    const i32 min_x = std::max<i32>(0, static_cast<i32>(std::floor(std::min({x0, x1, x2}))));
    const i32 max_x = std::min<i32>(static_cast<i32>(width_) - 1,
                                    static_cast<i32>(std::ceil(std::max({x0, x1, x2}))));
    const i32 min_y = std::max<i32>(0, static_cast<i32>(std::floor(std::min({y0, y1, y2}))));
    const i32 max_y = std::min<i32>(static_cast<i32>(height_) - 1,
                                    static_cast<i32>(std::ceil(std::max({y0, y1, y2}))));
    if (min_x > max_x || min_y > max_y) {
        return;
    }

    ++stats_.triangles_rasterized;

    const f32 inv_area = 1.0F / area;

    // Perspective-weighted UV attributes.
    const f32 u0w = p0->uv.x * w0;
    const f32 v0w = p0->uv.y * w0;
    const f32 u1w = p1->uv.x * w1;
    const f32 v1w = p1->uv.y * w1;
    const f32 u2w = p2->uv.x * w2;
    const f32 v2w = p2->uv.y * w2;

    const Vec3 c0 = p0->light_rgb;
    const Vec3 c1 = p1->light_rgb;
    const Vec3 c2 = p2->light_rgb;

    const f32 f0 = p0->fog_factor;
    const f32 f1 = p1->fog_factor;
    const f32 f2 = p2->fog_factor;

    const bool has_tex = params.texture.valid();
    const u32 tex_w = has_tex ? params.texture.width : 0U;
    const u32 tex_h = has_tex ? params.texture.height : 0U;
    const u8* tex_px = has_tex ? params.texture.rgba_pixels : nullptr;
    const bool tex_repeat = has_tex ? params.texture.repeat : false;
    const f32 ftex_w = static_cast<f32>(tex_w);
    const f32 ftex_h = static_cast<f32>(tex_h);

    const bool use_fog = light_.enable_fog && !params.unlit;
    const f32 fog_r = static_cast<f32>(light_.fog_color.r);
    const f32 fog_g = static_cast<f32>(light_.fog_color.g);
    const f32 fog_b = static_cast<f32>(light_.fog_color.b);

    // Incremental edge-function deltas for fast inner loop.
    const f32 d0_dx = y2 - y1;
    const f32 d0_dy = -(x2 - x1);
    const f32 d1_dx = y0 - y2;
    const f32 d1_dy = -(x0 - x2);
    const f32 d2_dx = y1 - y0;
    const f32 d2_dy = -(x1 - x0);

    const f32 start_px = static_cast<f32>(min_x) + 0.5F;
    const f32 start_py = static_cast<f32>(min_y) + 0.5F;
    f32 e0_row = edge_func(x1, y1, x2, y2, start_px, start_py);
    f32 e1_row = edge_func(x2, y2, x0, y0, start_px, start_py);
    f32 e2_row = edge_func(x0, y0, x1, y1, start_px, start_py);

    u8* color_dst = color_buffer_.data();
    f32* z_dst = depth_buffer_.data();

    for (i32 py = min_y; py <= max_y; ++py) {
        f32 e0 = e0_row;
        f32 e1 = e1_row;
        f32 e2 = e2_row;
        const usize row_off = static_cast<usize>(py) * static_cast<usize>(width_);

        for (i32 px = min_x; px <= max_x; ++px) {
            if (e0 >= 0.0F && e1 >= 0.0F && e2 >= 0.0F) {
                if (params.dither_stipple) {
                    const u32 bx = static_cast<u32>(px) + static_cast<u32>(params.dither_phase);
                    const u32 by =
                        static_cast<u32>(py) + static_cast<u32>(params.dither_phase >> 1U);
                    if (!bayer4x4_pass(bx, by, params.dither_level)) {
                        e0 += d0_dx;
                        e1 += d1_dx;
                        e2 += d2_dx;
                        continue;
                    }
                }

                const f32 b0 = e0 * inv_area;
                const f32 b1 = e1 * inv_area;
                const f32 b2 = e2 * inv_area;

                const f32 depth = (b0 * z0 + b1 * z1 + b2 * z2) + params.depth_bias;
                const usize idx = row_off + static_cast<usize>(px);
                if (depth >= 0.0F && depth <= 1.0F && depth < z_dst[idx]) {
                    f32 out_r = b0 * c0.x + b1 * c1.x + b2 * c2.x;
                    f32 out_g = b0 * c0.y + b1 * c1.y + b2 * c2.y;
                    f32 out_b = b0 * c0.z + b1 * c1.z + b2 * c2.z;

                    if (has_tex) {
                        const f32 inv_w = b0 * w0 + b1 * w1 + b2 * w2;
                        const f32 w = inv_w > 1.0e-7F ? (1.0F / inv_w) : 1.0F;
                        f32 u = (b0 * u0w + b1 * u1w + b2 * u2w) * w;
                        f32 v = (b0 * v0w + b1 * v1w + b2 * v2w) * w;

                        if (tex_repeat) {
                            u = u - std::floor(u);
                            v = v - std::floor(v);
                        } else {
                            u = std::clamp(u, 0.0F, 0.9999F);
                            v = std::clamp(v, 0.0F, 0.9999F);
                        }

                        const u32 tx = std::min(tex_w - 1U, static_cast<u32>(u * ftex_w));
                        const u32 ty = std::min(tex_h - 1U, static_cast<u32>(v * ftex_h));
                        const usize tidx = (static_cast<usize>(ty) * static_cast<usize>(tex_w) +
                                            static_cast<usize>(tx)) *
                                           4U;
                        if (tex_px[tidx + 3U] < 128U) {
                            e0 += d0_dx;
                            e1 += d1_dx;
                            e2 += d2_dx;
                            continue;
                        }
                        out_r *= static_cast<f32>(tex_px[tidx + 0U]) * (1.0F / 255.0F);
                        out_g *= static_cast<f32>(tex_px[tidx + 1U]) * (1.0F / 255.0F);
                        out_b *= static_cast<f32>(tex_px[tidx + 2U]) * (1.0F / 255.0F);
                    }

                    if (use_fog) {
                        const f32 fog = b0 * f0 + b1 * f1 + b2 * f2;
                        out_r = out_r + (fog_r - out_r) * fog;
                        out_g = out_g + (fog_g - out_g) * fog;
                        out_b = out_b + (fog_b - out_b) * fog;
                    }

                    if (params.write_depth) {
                        z_dst[idx] = depth;
                    }
                    const usize cidx = idx * 4U;
                    color_dst[cidx + 0U] = clamp_u8(out_r);
                    color_dst[cidx + 1U] = clamp_u8(out_g);
                    color_dst[cidx + 2U] = clamp_u8(out_b);
                    color_dst[cidx + 3U] = 255U;
                    ++stats_.pixels_shaded;
                }
            }

            e0 += d0_dx;
            e1 += d1_dx;
            e2 += d2_dx;
        }

        e0_row += d0_dy;
        e1_row += d1_dy;
        e2_row += d2_dy;
    }
}

void Rasterizer3D::draw_line_3d(Vec3 a, Vec3 b, Color color, f32 depth_bias, bool write_depth) {
    if (width_ == 0U || height_ == 0U) {
        return;
    }

    Vec4 ca = view_proj_ * Vec4{a.x, a.y, a.z, 1.0F};
    Vec4 cb = view_proj_ * Vec4{b.x, b.y, b.z, 1.0F};
    const f32 da = ca.z + ca.w;
    const f32 db = cb.z + cb.w;
    if (da < 0.0F && db < 0.0F) {
        return;
    }
    if (da < 0.0F) {
        const f32 t = da / (da - db);
        ca = lerp(ca, cb, t);
    } else if (db < 0.0F) {
        const f32 t = da / (da - db);
        cb = lerp(ca, cb, t);
    }
    if (ca.w <= 1.0e-5F || cb.w <= 1.0e-5F) {
        return;
    }

    const f32 fw = static_cast<f32>(width_);
    const f32 fh = static_cast<f32>(height_);
    const f32 ax = (ca.x / ca.w * 0.5F + 0.5F) * fw;
    const f32 ay = (0.5F - ca.y / ca.w * 0.5F) * fh;
    const f32 az = ca.z / ca.w * 0.5F + 0.5F + depth_bias;
    const f32 bx = (cb.x / cb.w * 0.5F + 0.5F) * fw;
    const f32 by = (0.5F - cb.y / cb.w * 0.5F) * fh;
    const f32 bz = cb.z / cb.w * 0.5F + 0.5F + depth_bias;

    const f32 dx = bx - ax;
    const f32 dy = by - ay;
    const i32 steps = std::min(1024, std::max(1, static_cast<i32>(std::ceil(std::max(std::abs(dx), std::abs(dy))))));

    u8* color_dst = color_buffer_.data();
    f32* z_dst = depth_buffer_.data();
    for (i32 i = 0; i <= steps; ++i) {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(steps);
        const i32 px = static_cast<i32>(std::lround(ax + dx * t));
        const i32 py = static_cast<i32>(std::lround(ay + dy * t));
        if (px < 0 || py < 0 || static_cast<u32>(px) >= width_ || static_cast<u32>(py) >= height_) {
            continue;
        }
        const f32 depth = az + (bz - az) * t;
        const usize idx = static_cast<usize>(py) * static_cast<usize>(width_) + static_cast<usize>(px);
        if (depth >= 0.0F && depth <= 1.0F && depth <= z_dst[idx]) {
            if (write_depth) {
                z_dst[idx] = depth;
            }
            const usize cidx = idx * 4U;
            color_dst[cidx + 0U] = color.r;
            color_dst[cidx + 1U] = color.g;
            color_dst[cidx + 2U] = color.b;
            color_dst[cidx + 3U] = 255U;
        }
    }
}

void Rasterizer3D::draw_aabb_wireframe(Vec3 min_pt, Vec3 max_pt, Color color) {
    const Vec3 c000{min_pt.x, min_pt.y, min_pt.z};
    const Vec3 c100{max_pt.x, min_pt.y, min_pt.z};
    const Vec3 c110{max_pt.x, max_pt.y, min_pt.z};
    const Vec3 c010{min_pt.x, max_pt.y, min_pt.z};
    const Vec3 c001{min_pt.x, min_pt.y, max_pt.z};
    const Vec3 c101{max_pt.x, min_pt.y, max_pt.z};
    const Vec3 c111{max_pt.x, max_pt.y, max_pt.z};
    const Vec3 c011{min_pt.x, max_pt.y, max_pt.z};

    draw_line_3d(c000, c100, color);
    draw_line_3d(c100, c110, color);
    draw_line_3d(c110, c010, color);
    draw_line_3d(c010, c000, color);

    draw_line_3d(c001, c101, color);
    draw_line_3d(c101, c111, color);
    draw_line_3d(c111, c011, color);
    draw_line_3d(c011, c001, color);

    draw_line_3d(c000, c001, color);
    draw_line_3d(c100, c101, color);
    draw_line_3d(c110, c111, color);
    draw_line_3d(c010, c011, color);
}

void Rasterizer3D::ensure_contact_shadow_mesh() {
    if (!contact_shadow_mesh_.empty()) {
        return;
    }
    contact_shadow_mesh_.append_plane_xz({0.0F, 0.0F, 0.0F}, {0.5F, 0.5F},
                                         Color{255U, 255U, 255U, 255U});
}

void Rasterizer3D::draw_contact_shadow(Vec3 world_pos, f32 size_x, f32 size_z, Color color,
                                       u8 dither_level, f32 y_offset) {
    if (size_x <= 0.0F || size_z <= 0.0F || !std::isfinite(size_x) || !std::isfinite(size_z) ||
        !std::isfinite(world_pos.x) || !std::isfinite(world_pos.y) ||
        !std::isfinite(world_pos.z)) {
        return;
    }
    ensure_contact_shadow_mesh();
    const Mat4 model = mat4_translation({world_pos.x, world_pos.y + y_offset, world_pos.z}) *
                       mat4_scale({size_x, 1.0F, size_z});
    draw_mesh(contact_shadow_mesh_, DrawParams3D{
                                        .model = model,
                                        .tint = color,
                                        .depth_bias = -0.0004F,
                                        .unlit = true,
                                        .dither_stipple = true,
                                        .dither_level = dither_level,
                                        .write_depth = false,
                                    });
}

void Rasterizer3D::apply_depth_outline(f32 depth_threshold, Color outline_color,
                                       f32 max_depth) noexcept {
    if (width_ < 2U || height_ < 2U || !std::isfinite(depth_threshold) || depth_threshold <= 0.0F ||
        !std::isfinite(max_depth)) {
        return;
    }

    const f32* z_buf = depth_buffer_.data();
    u8* color_dst = color_buffer_.data();
    const f32 or_f = static_cast<f32>(outline_color.r);
    const f32 og_f = static_cast<f32>(outline_color.g);
    const f32 ob_f = static_cast<f32>(outline_color.b);
    constexpr f32 kBlend = 0.78F;
    constexpr f32 kInvBlend = 1.0F - kBlend;

    for (u32 y = 0U; y < height_; ++y) {
        const usize row = static_cast<usize>(y) * static_cast<usize>(width_);
        for (u32 x = 0U; x < width_; ++x) {
            const usize idx = row + static_cast<usize>(x);
            const f32 d = z_buf[idx];
            if (d >= max_depth) {
                continue;
            }
            f32 max_jump = 0.0F;
            if (x > 0U) {
                max_jump = std::max(max_jump, z_buf[idx - 1U] - d);
            }
            if (x + 1U < width_) {
                max_jump = std::max(max_jump, z_buf[idx + 1U] - d);
            }
            if (y > 0U) {
                max_jump = std::max(max_jump, z_buf[idx - static_cast<usize>(width_)] - d);
            }
            if (y + 1U < height_) {
                max_jump = std::max(max_jump, z_buf[idx + static_cast<usize>(width_)] - d);
            }

            if (max_jump > depth_threshold) {
                const usize cidx = idx * 4U;
                color_dst[cidx + 0U] =
                    clamp_u8(static_cast<f32>(color_dst[cidx + 0U]) * kInvBlend + or_f * kBlend);
                color_dst[cidx + 1U] =
                    clamp_u8(static_cast<f32>(color_dst[cidx + 1U]) * kInvBlend + og_f * kBlend);
                color_dst[cidx + 2U] =
                    clamp_u8(static_cast<f32>(color_dst[cidx + 2U]) * kInvBlend + ob_f * kBlend);
                color_dst[cidx + 3U] = 255U;
            }
        }
    }
}

void Rasterizer3D::apply_bayer_vignette(f32 intensity, Color tint, f32 inner_radius) noexcept {
    if (width_ == 0U || height_ == 0U || !std::isfinite(intensity) || intensity <= 0.0F) {
        return;
    }
    const f32 safe_intensity = std::clamp(intensity, 0.0F, 1.0F);
    const f32 safe_inner =
        std::isfinite(inner_radius) ? std::clamp(inner_radius, 0.0F, 1.35F) : 0.52F;
    const f32 safe_inner_sq = safe_inner * safe_inner;
    const f32 outer = std::max(safe_inner + 0.05F, 1.41421356F);
    const f32 inv_w = 1.0F / static_cast<f32>(width_);
    const f32 inv_h = 1.0F / static_cast<f32>(height_);
    u8* color_dst = color_buffer_.data();

    for (u32 y = 0U; y < height_; ++y) {
        const f32 ny = ((static_cast<f32>(y) + 0.5F) * inv_h - 0.5F) * 2.0F;
        const f32 ny2 = ny * ny;
        const usize row = static_cast<usize>(y) * static_cast<usize>(width_);

        for (u32 x = 0U; x < width_; ++x) {
            const f32 nx = ((static_cast<f32>(x) + 0.5F) * inv_w - 0.5F) * 2.0F;
            const f32 r_sq = nx * nx + ny2;
            if (r_sq <= safe_inner_sq) {
                continue;
            }
            const f32 r = std::sqrt(r_sq);
            const f32 edge_t = smoothstep(safe_inner, outer, r);
            const f32 cov = std::clamp(edge_t * safe_intensity, 0.0F, 1.0F);
            const u8 level = static_cast<u8>(std::floor(cov * 16.0F + 0.5F));
            if (bayer4x4_pass(x, y, level)) {
                const usize cidx = (row + static_cast<usize>(x)) * 4U;
                color_dst[cidx + 0U] = tint.r;
                color_dst[cidx + 1U] = tint.g;
                color_dst[cidx + 2U] = tint.b;
                color_dst[cidx + 3U] = 255U;
            }
        }
    }
}

void Rasterizer3D::apply_color_flash(Color tint, f32 strength) noexcept {
    if (width_ == 0U || height_ == 0U || !std::isfinite(strength) || strength <= 0.0F) {
        return;
    }
    const f32 s = std::clamp(strength, 0.0F, 1.0F);
    const u8 level = static_cast<u8>(std::floor(s * 16.0F + 0.5F));
    if (level == 0U) {
        return;
    }

    u8* color_dst = color_buffer_.data();
    for (u32 y = 0U; y < height_; ++y) {
        const usize row = static_cast<usize>(y) * static_cast<usize>(width_);
        for (u32 x = 0U; x < width_; ++x) {
            if (bayer4x4_pass(x, y, level)) {
                const usize cidx = (row + static_cast<usize>(x)) * 4U;
                color_dst[cidx + 0U] = tint.r;
                color_dst[cidx + 1U] = tint.g;
                color_dst[cidx + 2U] = tint.b;
                color_dst[cidx + 3U] = 255U;
            }
        }
    }
}

namespace {

[[nodiscard]] inline f32 finite_clamp(f32 value, f32 lo, f32 hi, f32 fallback) noexcept {
    if (!std::isfinite(value)) {
        return fallback;
    }
    return std::clamp(value, lo, hi);
}

[[nodiscard]] inline f32 finite_min(f32 value, f32 lo, f32 fallback) noexcept {
    if (!std::isfinite(value)) {
        return fallback;
    }
    return std::max(lo, value);
}

[[nodiscard]] inline bool is_finite_vec3(Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

}  // namespace

void OrbitCameraRig3D::capture_previous() noexcept {
    prev_pitch_deg_ = pitch_deg_;
    prev_yaw_deg_ = yaw_deg_;
    prev_distance_ = distance_;
    prev_fov_deg_ = fov_deg_;
    prev_focus_ = current_focus_;
    prev_trauma_ = trauma_;
    prev_shake_clock_ = shake_clock_;
}

void OrbitCameraRig3D::snap_to_target() noexcept {
    pitch_deg_ = finite_clamp(target_preset_.pitch_deg, 5.0F, 88.5F, 60.0F);
    yaw_deg_ = std::isfinite(target_preset_.yaw_deg) ? std::remainder(target_preset_.yaw_deg, 360.0F)
                                                     : 0.0F;
    distance_ = finite_min(target_preset_.distance, 0.5F, 40.0F);
    fov_deg_ = finite_clamp(target_preset_.fov_deg, 10.0F, 120.0F, 40.0F);
    if (is_finite_vec3(anchor_focus_)) {
        current_focus_ = anchor_focus_;
    }
    capture_previous();
}

void OrbitCameraRig3D::add_trauma(f32 amount) noexcept {
    if (!std::isfinite(amount) || amount <= 0.0F) {
        return;
    }
    trauma_ = std::clamp(trauma_ + amount, 0.0F, 1.0F);
}

void OrbitCameraRig3D::update(f32 dt, const Vec3* follow_pos) noexcept {
    if (!std::isfinite(dt) || dt <= 0.0F) {
        return;
    }
    const f32 safe_dt = std::clamp(dt, 0.0F, 0.1F);
    shake_clock_ += safe_dt;
    if (trauma_ > 0.0F) {
        const f32 decay = (std::isfinite(trauma_decay_) && trauma_decay_ > 0.0F) ? trauma_decay_
                                                                                : 1.9F;
        trauma_ = std::max(0.0F, trauma_ - safe_dt * decay);
    }

    const f32 speed = (std::isfinite(blend_speed_) && blend_speed_ > 0.0F) ? blend_speed_ : 7.5F;
    const f32 blend = exp_decay_factor(speed, safe_dt);

    const f32 tgt_pitch = finite_clamp(target_preset_.pitch_deg, 5.0F, 88.5F, pitch_deg_);
    const f32 tgt_yaw = std::isfinite(target_preset_.yaw_deg) ? target_preset_.yaw_deg : yaw_deg_;
    const f32 tgt_dist = finite_min(target_preset_.distance, 0.5F, distance_);
    const f32 tgt_fov = finite_clamp(target_preset_.fov_deg, 10.0F, 120.0F, fov_deg_);

    pitch_deg_ += (tgt_pitch - pitch_deg_) * blend;
    yaw_deg_ = std::remainder(yaw_deg_ + std::remainder(tgt_yaw - yaw_deg_, 360.0F) * blend, 360.0F);
    distance_ += (tgt_dist - distance_) * blend;
    fov_deg_ += (tgt_fov - fov_deg_) * blend;

    const Vec3 safe_anchor = is_finite_vec3(anchor_focus_) ? anchor_focus_ : current_focus_;
    Vec3 desired_focus = safe_anchor;
    const f32 fw = finite_clamp(target_preset_.follow_weight, 0.0F, 1.0F, 0.0F);
    if (follow_pos != nullptr && fw > 0.0F && is_finite_vec3(*follow_pos)) {
        desired_focus.x = safe_anchor.x + (follow_pos->x - safe_anchor.x) * fw;
        desired_focus.y = safe_anchor.y + (follow_pos->y - safe_anchor.y) * fw;
        desired_focus.z = safe_anchor.z + (follow_pos->z - safe_anchor.z) * fw;
    }
    current_focus_ = lerp(current_focus_, desired_focus, blend);
}

Camera3D OrbitCameraRig3D::build_camera(f32 alpha) const noexcept {
    constexpr f32 kDegToRad = kPi / 180.0F;
    const f32 t = std::isfinite(alpha) ? std::clamp(alpha, 0.0F, 1.0F) : 1.0F;

    const f32 curr_pitch = finite_clamp(pitch_deg_, 5.0F, 88.5F, 60.0F);
    const f32 prev_pitch = finite_clamp(prev_pitch_deg_, 5.0F, 88.5F, curr_pitch);
    const f32 interp_pitch = prev_pitch + (curr_pitch - prev_pitch) * t;

    const f32 curr_yaw = std::isfinite(yaw_deg_) ? yaw_deg_ : 0.0F;
    const f32 prev_yaw = std::isfinite(prev_yaw_deg_) ? prev_yaw_deg_ : curr_yaw;
    const f32 interp_yaw =
        std::remainder(prev_yaw + wrapped_delta(prev_yaw, curr_yaw, 360.0F) * t, 360.0F);

    const f32 curr_dist = finite_min(distance_, 0.5F, 40.0F);
    const f32 prev_dist = finite_min(prev_distance_, 0.5F, curr_dist);
    const f32 interp_dist = prev_dist + (curr_dist - prev_dist) * t;

    const f32 curr_fov = finite_clamp(fov_deg_, 10.0F, 120.0F, 40.0F);
    const f32 prev_fov = finite_clamp(prev_fov_deg_, 10.0F, 120.0F, curr_fov);
    const f32 interp_fov = prev_fov + (curr_fov - prev_fov) * t;

    const Vec3 curr_focus = is_finite_vec3(current_focus_) ? current_focus_ : Vec3{0.0F, 0.0F, 0.0F};
    const Vec3 prev_focus = is_finite_vec3(prev_focus_) ? prev_focus_ : curr_focus;
    Vec3 target = lerp(prev_focus, curr_focus, t);

    const f32 curr_trauma = std::isfinite(trauma_) ? std::clamp(trauma_, 0.0F, 1.0F) : 0.0F;
    const f32 prev_trauma =
        std::isfinite(prev_trauma_) ? std::clamp(prev_trauma_, 0.0F, 1.0F) : curr_trauma;
    const f32 interp_trauma = prev_trauma + (curr_trauma - prev_trauma) * t;
    const f32 curr_shake_clk = std::isfinite(shake_clock_) ? shake_clock_ : 0.0F;
    const f32 prev_shake_clk =
        std::isfinite(prev_shake_clock_) ? prev_shake_clock_ : curr_shake_clk;
    const f32 interp_shake_clk = prev_shake_clk + (curr_shake_clk - prev_shake_clk) * t;

    if (interp_trauma > 0.001F && std::isfinite(shake_amplitude_) && shake_amplitude_ > 0.0F) {
        const f32 mag = interp_trauma * interp_trauma * shake_amplitude_;
        target.x += std::sin(interp_shake_clk * 58.0F) * mag;
        target.z += std::cos(interp_shake_clk * 47.0F) * mag;
    }

    const f32 pitch_rad = interp_pitch * kDegToRad;
    const f32 yaw_rad = interp_yaw * kDegToRad;
    const f32 cam_y = interp_dist * std::sin(pitch_rad);
    const f32 horiz = interp_dist * std::cos(pitch_rad);
    const f32 cam_x = horiz * std::sin(yaw_rad);
    const f32 cam_z = horiz * std::cos(yaw_rad);

    const f32 near_z = finite_min(target_preset_.near_z, 0.05F, 2.0F);
    const f32 far_z = finite_min(target_preset_.far_z, near_z + 1.0F, near_z + 100.0F);
    return Camera3D{
        .eye = {target.x + cam_x, target.y + cam_y, target.z + cam_z},
        .target = target,
        .up = {0.0F, 1.0F, 0.0F},
        .fov_y_rad = interp_fov * kDegToRad,
        .near_z = near_z,
        .far_z = far_z,
    };
}

bool Viewport3D::initialize(Renderer& renderer, u32 width, u32 height, ScaleMode scale_mode) {
    shutdown(renderer);
    if (width == 0U || height == 0U) {
        return false;
    }
    texture_ = renderer.create_streaming_texture_rgba(width, height, scale_mode,
                                                      TextureAlphaMode::Opaque);
    if (!texture_.valid()) {
        return false;
    }
    width_ = width;
    height_ = height;
    scale_mode_ = scale_mode;
    return true;
}

bool Viewport3D::resize(Renderer& renderer, u32 width, u32 height) {
    if (width == width_ && height == height_ && texture_.valid()) {
        return true;
    }
    return initialize(renderer, width, height, scale_mode_);
}

void Viewport3D::shutdown(Renderer& renderer) noexcept {
    if (texture_.valid()) {
        renderer.destroy_texture(texture_);
        texture_ = {};
    }
    width_ = 0U;
    height_ = 0U;
}

bool Viewport3D::present(Renderer& renderer, const Rasterizer3D& rasterizer, const RectF& dst) {
    return present(renderer, rasterizer.color_buffer(), dst);
}

bool Viewport3D::present(Renderer& renderer, const PixelBuffer& buffer, const RectF& dst) {
    if (buffer.empty()) {
        return false;
    }
    if (!texture_.valid() || buffer.width() != width_ || buffer.height() != height_) {
        if (!resize(renderer, buffer.width(), buffer.height())) {
            return false;
        }
    }
    if (!renderer.update_texture_rgba(texture_, buffer.width(), buffer.height(), buffer.data(),
                                      TextureAlphaMode::Opaque)) {
        return false;
    }
    renderer.draw_texture(
        texture_,
        RectF{0.0F, 0.0F, static_cast<f32>(width_), static_cast<f32>(height_)},
        dst);
    return true;
}

}  // namespace wope
