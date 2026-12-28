#include "f1_3d_assets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "wope/core/rng.hpp"
#include "wope/renderer/pixel_buffer.hpp"

namespace f1_racer_3d {

namespace {

constexpr wope::f32 kPi = 3.14159265F;
constexpr wope::f32 kTwoPi = 6.28318530F;

[[nodiscard]] wope::Color shade_color(wope::Color c, wope::f32 mul) noexcept {
    return scale_color_rgb(c, mul, mul, mul);
}

/// Appends a horizontal cylinder aligned along the Z axis (ideal for F1 wheels & barrels).
void append_cylinder_z(wope::Mesh3D& mesh, wope::Vec3 center, wope::f32 radius, wope::f32 width_z,
                       wope::u32 segments, wope::Color tread_col, wope::Color rim_col) {
    const wope::u32 segs = std::max<wope::u32>(6U, segments);
    const wope::f32 hz = width_z * 0.5F;
    const wope::f32 z0 = center.z - hz;
    const wope::f32 z1 = center.z + hz;

    for (wope::u32 i = 0U; i < segs; ++i) {
        const wope::f32 a0 = (static_cast<wope::f32>(i) / static_cast<wope::f32>(segs)) * kTwoPi;
        const wope::f32 a1 =
            (static_cast<wope::f32>(i + 1U) / static_cast<wope::f32>(segs)) * kTwoPi;
        const wope::f32 c0 = std::cos(a0);
        const wope::f32 s0 = std::sin(a0);
        const wope::f32 c1 = std::cos(a1);
        const wope::f32 s1 = std::sin(a1);

        const wope::Vec3 n0{c0, s0, 0.0F};
        const wope::Vec3 n1{c1, s1, 0.0F};
        const wope::Color tc = (i & 1U) == 0U ? tread_col : shade_color(tread_col, 0.86F);

        // Outer tire tread quad (CCW facing outward).
        mesh.append_quad(
            wope::Vertex3D{.position = {center.x + c0 * radius, center.y + s0 * radius, z0},
                           .normal = n0,
                           .uv = {0.0F, 0.0F},
                           .color = tc},
            wope::Vertex3D{.position = {center.x + c1 * radius, center.y + s1 * radius, z0},
                           .normal = n1,
                           .uv = {1.0F, 0.0F},
                           .color = tc},
            wope::Vertex3D{.position = {center.x + c1 * radius, center.y + s1 * radius, z1},
                           .normal = n1,
                           .uv = {1.0F, 1.0F},
                           .color = tc},
            wope::Vertex3D{.position = {center.x + c0 * radius, center.y + s0 * radius, z1},
                           .normal = n0,
                           .uv = {0.0F, 1.0F},
                           .color = tc});

        // Sidewall caps (+Z and -Z) with inner alloy hub color.
        const wope::f32 hub_r = radius * 0.56F;
        // +Z cap
        mesh.append_quad(
            wope::Vertex3D{.position = {center.x + c0 * hub_r, center.y + s0 * hub_r, z1},
                           .normal = {0.0F, 0.0F, 1.0F},
                           .color = tread_col},
            wope::Vertex3D{.position = {center.x + c0 * radius, center.y + s0 * radius, z1},
                           .normal = {0.0F, 0.0F, 1.0F},
                           .color = tread_col},
            wope::Vertex3D{.position = {center.x + c1 * radius, center.y + s1 * radius, z1},
                           .normal = {0.0F, 0.0F, 1.0F},
                           .color = tread_col},
            wope::Vertex3D{.position = {center.x + c1 * hub_r, center.y + s1 * hub_r, z1},
                           .normal = {0.0F, 0.0F, 1.0F},
                           .color = tread_col});
        mesh.append_triangle(
            wope::Vertex3D{.position = {center.x, center.y, z1},
                           .normal = {0.0F, 0.0F, 1.0F},
                           .color = rim_col},
            wope::Vertex3D{.position = {center.x + c0 * hub_r, center.y + s0 * hub_r, z1},
                           .normal = {0.0F, 0.0F, 1.0F},
                           .color = (i & 1U) == 0U ? rim_col : shade_color(rim_col, 0.72F)},
            wope::Vertex3D{.position = {center.x + c1 * hub_r, center.y + s1 * hub_r, z1},
                           .normal = {0.0F, 0.0F, 1.0F},
                           .color = (i & 1U) == 0U ? rim_col : shade_color(rim_col, 0.72F)});

        // -Z cap
        mesh.append_quad(
            wope::Vertex3D{.position = {center.x + c1 * hub_r, center.y + s1 * hub_r, z0},
                           .normal = {0.0F, 0.0F, -1.0F},
                           .color = tread_col},
            wope::Vertex3D{.position = {center.x + c1 * radius, center.y + s1 * radius, z0},
                           .normal = {0.0F, 0.0F, -1.0F},
                           .color = tread_col},
            wope::Vertex3D{.position = {center.x + c0 * radius, center.y + s0 * radius, z0},
                           .normal = {0.0F, 0.0F, -1.0F},
                           .color = tread_col},
            wope::Vertex3D{.position = {center.x + c0 * hub_r, center.y + s0 * hub_r, z0},
                           .normal = {0.0F, 0.0F, -1.0F},
                           .color = tread_col});
        mesh.append_triangle(
            wope::Vertex3D{.position = {center.x, center.y, z0},
                           .normal = {0.0F, 0.0F, -1.0F},
                           .color = rim_col},
            wope::Vertex3D{.position = {center.x + c1 * hub_r, center.y + s1 * hub_r, z0},
                           .normal = {0.0F, 0.0F, -1.0F},
                           .color = (i & 1U) == 0U ? rim_col : shade_color(rim_col, 0.72F)},
            wope::Vertex3D{.position = {center.x + c0 * hub_r, center.y + s0 * hub_r, z0},
                           .normal = {0.0F, 0.0F, -1.0F},
                           .color = (i & 1U) == 0U ? rim_col : shade_color(rim_col, 0.72F)});
    }
}

/// Appends an extruded oriented wall/curb prism along 2D XZ endpoints [a, b] with thickness and Y span.
void append_oriented_wall_xz(wope::Mesh3D& mesh, wope::Vec2 a, wope::Vec2 b, wope::f32 half_thick,
                             wope::f32 y_bot, wope::f32 y_top, wope::Color side_col,
                             wope::Color top_col, bool include_caps = false,
                             wope::f32 uv_u_scale = 0.5F) {
    const wope::Vec2 d = b - a;
    const wope::f32 len = wope::length(d);
    if (len < 0.001F) {
        return;
    }
    const wope::Vec2 t = d / len;
    const wope::Vec2 n{-t.y, t.x};

    const wope::Vec2 aL = a - n * half_thick;
    const wope::Vec2 aR = a + n * half_thick;
    const wope::Vec2 bL = b - n * half_thick;
    const wope::Vec2 bR = b + n * half_thick;

    const wope::f32 u1 = std::max(0.25F, len * uv_u_scale);

    // Top face (+Y)
    mesh.append_quad(
        wope::Vertex3D{.position = {aL.x, y_top, aL.y}, .normal = {0.0F, 1.0F, 0.0F},
                       .uv = {0.0F, 0.0F}, .color = top_col},
        wope::Vertex3D{.position = {aR.x, y_top, aR.y}, .normal = {0.0F, 1.0F, 0.0F},
                       .uv = {0.0F, 1.0F}, .color = top_col},
        wope::Vertex3D{.position = {bR.x, y_top, bR.y}, .normal = {0.0F, 1.0F, 0.0F},
                       .uv = {u1, 1.0F}, .color = top_col},
        wope::Vertex3D{.position = {bL.x, y_top, bL.y}, .normal = {0.0F, 1.0F, 0.0F},
                       .uv = {u1, 0.0F}, .color = top_col});

    // Right face (+n)
    const wope::Vec3 nR{n.x, 0.0F, n.y};
    mesh.append_quad(
        wope::Vertex3D{.position = {aR.x, y_bot, aR.y}, .normal = nR,
                       .uv = {0.0F, 1.0F}, .color = side_col},
        wope::Vertex3D{.position = {bR.x, y_bot, bR.y}, .normal = nR,
                       .uv = {u1, 1.0F}, .color = side_col},
        wope::Vertex3D{.position = {bR.x, y_top, bR.y}, .normal = nR,
                       .uv = {u1, 0.0F}, .color = side_col},
        wope::Vertex3D{.position = {aR.x, y_top, aR.y}, .normal = nR,
                       .uv = {0.0F, 0.0F}, .color = side_col});

    // Left face (-n)
    const wope::Vec3 nL{-n.x, 0.0F, -n.y};
    mesh.append_quad(
        wope::Vertex3D{.position = {bL.x, y_bot, bL.y}, .normal = nL,
                       .uv = {0.0F, 1.0F}, .color = side_col},
        wope::Vertex3D{.position = {aL.x, y_bot, aL.y}, .normal = nL,
                       .uv = {u1, 1.0F}, .color = side_col},
        wope::Vertex3D{.position = {aL.x, y_top, aL.y}, .normal = nL,
                       .uv = {u1, 0.0F}, .color = side_col},
        wope::Vertex3D{.position = {bL.x, y_top, bL.y}, .normal = nL,
                       .uv = {0.0F, 0.0F}, .color = side_col});

    if (include_caps) {
        const wope::Vec3 nA{-t.x, 0.0F, -t.y};
        mesh.append_quad(
            wope::Vertex3D{.position = {aL.x, y_bot, aL.y}, .normal = nA, .color = side_col},
            wope::Vertex3D{.position = {aR.x, y_bot, aR.y}, .normal = nA, .color = side_col},
            wope::Vertex3D{.position = {aR.x, y_top, aR.y}, .normal = nA, .color = side_col},
            wope::Vertex3D{.position = {aL.x, y_top, aL.y}, .normal = nA, .color = side_col});

        const wope::Vec3 nB{t.x, 0.0F, t.y};
        mesh.append_quad(
            wope::Vertex3D{.position = {bR.x, y_bot, bR.y}, .normal = nB, .color = side_col},
            wope::Vertex3D{.position = {bL.x, y_bot, bL.y}, .normal = nB, .color = side_col},
            wope::Vertex3D{.position = {bL.x, y_top, bL.y}, .normal = nB, .color = side_col},
            wope::Vertex3D{.position = {bR.x, y_top, bR.y}, .normal = nB, .color = side_col});
    }
}

/// Appends a sloped 3D deck/soffit ribbon quad between cross-sections [aL, aR] at y0 and [bL, bR] at y1.
void append_sloped_ribbon_quad(wope::Mesh3D& mesh, wope::Vec2 aL, wope::Vec2 aR, wope::Vec2 bL,
                               wope::Vec2 bR, wope::f32 y0, wope::f32 y1, wope::Color col,
                               bool face_down = false) {
    const wope::Vec3 p_aL{aL.x, y0, aL.y};
    const wope::Vec3 p_aR{aR.x, y0, aR.y};
    const wope::Vec3 p_bR{bR.x, y1, bR.y};
    const wope::Vec3 p_bL{bL.x, y1, bL.y};
    const wope::Vec3 e1 = p_aR - p_aL;
    const wope::Vec3 e2 = p_bR - p_aR;
    wope::Vec3 normal = wope::normalized(wope::cross(e1, e2));
    if (wope::length_sq(normal) < 0.0001F) {
        normal = {0.0F, 1.0F, 0.0F};
    }
    if (face_down) {
        normal = -normal;
        mesh.append_quad(
            wope::Vertex3D{.position = p_bL, .normal = normal, .color = col},
            wope::Vertex3D{.position = p_bR, .normal = normal, .color = col},
            wope::Vertex3D{.position = p_aR, .normal = normal, .color = col},
            wope::Vertex3D{.position = p_aL, .normal = normal, .color = col});
    } else {
        mesh.append_quad(
            wope::Vertex3D{.position = p_aL, .normal = normal, .color = col},
            wope::Vertex3D{.position = p_aR, .normal = normal, .color = col},
            wope::Vertex3D{.position = p_bR, .normal = normal, .color = col},
            wope::Vertex3D{.position = p_bL, .normal = normal, .color = col});
    }
}

/// Appends a seamlessly mitred sloped viaduct parapet/girder prism with independent Y heights at a and b.
void append_sloped_wall_strip_xz(wope::Mesh3D& mesh, wope::Vec2 aL, wope::Vec2 aR, wope::Vec2 bL,
                                 wope::Vec2 bR, wope::f32 y0_bot, wope::f32 y0_top,
                                 wope::f32 y1_bot, wope::f32 y1_top, wope::Color side_col,
                                 wope::Color top_col, bool cap_start = false, bool cap_end = false,
                                 bool include_bottom = false, wope::f32 uv_u_scale = 0.45F) {
    const wope::Vec2 mid_a = (aL + aR) * 0.5F;
    const wope::Vec2 mid_b = (bL + bR) * 0.5F;
    const wope::Vec2 d = mid_b - mid_a;
    const wope::f32 len = wope::length(d);
    if (len < 0.001F) {
        return;
    }
    const wope::Vec2 t = d / len;
    const wope::Vec2 n{-t.y, t.x};
    const wope::f32 u1 = std::max(0.20F, len * uv_u_scale);

    // Sloped top face (+Y tilted along ramp).
    const wope::Vec3 t_aL{aL.x, y0_top, aL.y};
    const wope::Vec3 t_aR{aR.x, y0_top, aR.y};
    const wope::Vec3 t_bR{bR.x, y1_top, bR.y};
    const wope::Vec3 t_bL{bL.x, y1_top, bL.y};
    wope::Vec3 top_n = wope::normalized(wope::cross(t_aR - t_aL, t_bR - t_aR));
    if (wope::length_sq(top_n) < 0.0001F) {
        top_n = {0.0F, 1.0F, 0.0F};
    }
    mesh.append_quad(
        wope::Vertex3D{.position = t_aL, .normal = top_n, .uv = {0.0F, 0.0F}, .color = top_col},
        wope::Vertex3D{.position = t_aR, .normal = top_n, .uv = {0.0F, 1.0F}, .color = top_col},
        wope::Vertex3D{.position = t_bR, .normal = top_n, .uv = {u1, 1.0F}, .color = top_col},
        wope::Vertex3D{.position = t_bL, .normal = top_n, .uv = {u1, 0.0F}, .color = top_col});

    // Right face (+n)
    const wope::Vec3 nR{n.x, 0.0F, n.y};
    mesh.append_quad(
        wope::Vertex3D{.position = {aR.x, y0_bot, aR.y}, .normal = nR, .uv = {0.0F, 1.0F}, .color = side_col},
        wope::Vertex3D{.position = {bR.x, y1_bot, bR.y}, .normal = nR, .uv = {u1, 1.0F}, .color = side_col},
        wope::Vertex3D{.position = {bR.x, y1_top, bR.y}, .normal = nR, .uv = {u1, 0.0F}, .color = side_col},
        wope::Vertex3D{.position = {aR.x, y0_top, aR.y}, .normal = nR, .uv = {0.0F, 0.0F}, .color = side_col});

    // Left face (-n)
    const wope::Vec3 nL{-n.x, 0.0F, -n.y};
    mesh.append_quad(
        wope::Vertex3D{.position = {bL.x, y1_bot, bL.y}, .normal = nL, .uv = {0.0F, 1.0F}, .color = side_col},
        wope::Vertex3D{.position = {aL.x, y0_bot, aL.y}, .normal = nL, .uv = {u1, 1.0F}, .color = side_col},
        wope::Vertex3D{.position = {aL.x, y0_top, aL.y}, .normal = nL, .uv = {u1, 0.0F}, .color = side_col},
        wope::Vertex3D{.position = {bL.x, y1_top, bL.y}, .normal = nL, .uv = {0.0F, 0.0F}, .color = side_col});

    if (include_bottom && (y0_bot > 0.02F || y1_bot > 0.02F)) {
        append_sloped_ribbon_quad(mesh, aL, aR, bL, bR, y0_bot, y1_bot, shade_color(side_col, 0.55F),
                                  true);
    }

    if (cap_start) {
        const wope::Vec3 nA{-t.x, 0.0F, -t.y};
        mesh.append_quad(
            wope::Vertex3D{.position = {aL.x, y0_bot, aL.y}, .normal = nA, .color = side_col},
            wope::Vertex3D{.position = {aR.x, y0_bot, aR.y}, .normal = nA, .color = side_col},
            wope::Vertex3D{.position = {aR.x, y0_top, aR.y}, .normal = nA, .color = side_col},
            wope::Vertex3D{.position = {aL.x, y0_top, aL.y}, .normal = nA, .color = side_col});
    }
    if (cap_end) {
        const wope::Vec3 nB{t.x, 0.0F, t.y};
        mesh.append_quad(
            wope::Vertex3D{.position = {bR.x, y1_bot, bR.y}, .normal = nB, .color = side_col},
            wope::Vertex3D{.position = {bL.x, y1_bot, bL.y}, .normal = nB, .color = side_col},
            wope::Vertex3D{.position = {bL.x, y1_top, bL.y}, .normal = nB, .color = side_col},
            wope::Vertex3D{.position = {bR.x, y1_top, bR.y}, .normal = nB, .color = side_col});
    }
}

[[nodiscard]] F1Textures3D build_shared_textures() {
    F1Textures3D tex{};

    // 1. Skyscraper glass & facade window grid (32x32).
    {
        wope::PixelBuffer buf{32U, 32U};
        buf.clear({174U, 184U, 198U, 255U});
        for (wope::u32 y = 0U; y < 32U; ++y) {
            for (wope::u32 x = 0U; x < 32U; ++x) {
                const bool mullion_x = (x % 8U) < 2U;
                const bool floor_slab = (y % 8U) < 2U;
                if (mullion_x || floor_slab) {
                    const bool hi = (x % 8U == 0U) || (y % 8U == 0U);
                    buf.set_pixel(static_cast<wope::i32>(x), static_cast<wope::i32>(y),
                                  hi ? wope::Color{198U, 206U, 218U, 255U}
                                     : wope::Color{136U, 146U, 160U, 255U});
                } else {
                    const wope::u32 h = wope::hash_2d(x / 8U + 19U, y / 8U + 47U);
                    const bool lit = (h % 5U) == 0U;
                    const bool glint = ((x + y) % 8U) == 3U;
                    wope::Color win = lit ? wope::Color{238U, 224U, 174U, 255U}
                                          : wope::Color{76U, 114U, 152U, 255U};
                    if (glint && !lit) {
                        win = {124U, 168U, 206U, 255U};
                    }
                    buf.set_pixel(static_cast<wope::i32>(x), static_cast<wope::i32>(y), win);
                }
            }
        }
        tex.skyscraper = wope::Texture3D{std::move(buf), true};
    }

    // 2. Grandstand tiered colorful spectator texture (32x32).
    {
        wope::PixelBuffer buf{32U, 32U};
        buf.clear({88U, 96U, 108U, 255U});
        const std::array<wope::Color, 6> shirts = {{
            {226U, 44U, 44U, 255U},
            {48U, 164U, 238U, 255U},
            {250U, 206U, 52U, 255U},
            {242U, 244U, 248U, 255U},
            {62U, 204U, 104U, 255U},
            {238U, 126U, 38U, 255U},
        }};
        for (wope::u32 row = 0U; row < 8U; ++row) {
            const wope::i32 y0 = static_cast<wope::i32>(row * 4U);
            buf.fill_rect(0, y0, 32, 1, {56U, 62U, 72U, 255U});
            for (wope::u32 col = 0U; col < 10U; ++col) {
                const wope::u32 h = wope::hash_2d(col + 7U, row + 23U);
                if ((h % 7U) == 0U) {
                    continue;
                }
                const wope::i32 x0 = static_cast<wope::i32>(col * 3U + 1U);
                buf.fill_rect(x0, y0 + 1, 2, 1, {244U, 204U, 168U, 255U});
                buf.fill_rect(x0, y0 + 2, 2, 2, shirts[h % shirts.size()]);
            }
        }
        tex.grandstand = wope::Texture3D{std::move(buf), true};
    }

    // 3. Pit garage bay doors & F1 paddock stripe (32x32).
    {
        wope::PixelBuffer buf{32U, 32U};
        buf.clear({222U, 226U, 234U, 255U});
        buf.fill_rect(0, 0, 32, 6, {218U, 36U, 34U, 255U});
        buf.fill_rect(0, 6, 32, 2, {246U, 248U, 252U, 255U});
        for (wope::i32 bay = 0; bay < 3; ++bay) {
            const wope::i32 bx = 2 + bay * 10;
            buf.fill_rect(bx, 10, 8, 22, {34U, 38U, 46U, 255U});
            buf.fill_rect(bx + 1, 11, 6, 4, {68U, 76U, 92U, 255U});
            buf.fill_rect(bx + 1, 16, 6, 16, {22U, 24U, 30U, 255U});
        }
        tex.pit_garage = wope::Texture3D{std::move(buf), true};
    }

    // 4. Safety barrier chevron / tire wall pattern (32x16).
    {
        wope::PixelBuffer buf{32U, 16U};
        for (wope::u32 y = 0U; y < 16U; ++y) {
            for (wope::u32 x = 0U; x < 32U; ++x) {
                const bool top_band = y < 4U;
                const bool bot_band = y >= 13U;
                const bool stripe = ((x + y) / 8U) % 2U == 0U;
                if (top_band) {
                    buf.set_pixel(static_cast<wope::i32>(x), static_cast<wope::i32>(y),
                                  {242U, 244U, 248U, 255U});
                } else if (bot_band) {
                    buf.set_pixel(static_cast<wope::i32>(x), static_cast<wope::i32>(y),
                                  {148U, 154U, 164U, 255U});
                } else {
                    buf.set_pixel(static_cast<wope::i32>(x), static_cast<wope::i32>(y),
                                  stripe ? wope::Color{232U, 236U, 242U, 255U}
                                         : wope::Color{194U, 198U, 206U, 255U});
                }
            }
        }
        tex.barrier = wope::Texture3D{std::move(buf), true};
    }

    // 5. Bridge concrete & steel rail texture (32x16).
    {
        wope::PixelBuffer buf{32U, 16U};
        buf.clear({174U, 180U, 190U, 255U});
        buf.fill_rect(0, 0, 32, 3, {236U, 240U, 246U, 255U});
        buf.fill_rect(0, 6, 32, 3, {204U, 52U, 46U, 255U});
        for (wope::i32 x = 0; x < 32; x += 8) {
            buf.fill_rect(x, 0, 2, 16, {122U, 128U, 138U, 255U});
        }
        tex.bridge_rail = wope::Texture3D{std::move(buf), true};
    }

    return tex;
}

[[nodiscard]] F1CarMeshParts build_f1_car_mesh(const f1_racer::DriverProfile& driver) {
    F1CarMeshParts car{};
    const wope::Color pri = driver.primary_color;
    const wope::Color pri_dk = shade_color(pri, 0.72F);
    const wope::Color sec = driver.secondary_color;
    const wope::Color carbon{28U, 31U, 38U, 255U};
    const wope::Color carbon_hi{52U, 58U, 68U, 255U};
    const wope::Color visor{18U, 24U, 36U, 255U};
    const wope::Color tail_red{255U, 42U, 36U, 255U};

    // Underbody carbon floor & rear diffuser.
    car.chassis.append_box({-0.10F, 0.11F, 0.0F}, {0.98F, 0.045F, 0.56F}, carbon,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({-1.08F, 0.14F, 0.0F}, {0.14F, 0.07F, 0.42F}, carbon_hi,
                           wope::box_face::kTopAndSides);

    // Sculpted front nose cone tapering toward +X.
    car.chassis.append_tapered_box({0.84F, 0.25F, 0.0F}, {0.56F, 0.14F, 0.24F},
                                   {0.44F, 0.10F, 0.14F}, 0.11F, pri,
                                   wope::box_face::kTopAndSides);
    // Nose livery stripe.
    car.chassis.append_box({0.86F, 0.37F, 0.0F}, {0.36F, 0.025F, 0.075F}, sec,
                           wope::box_face::kTopAndSides);

    // Front wing mainplane + twin vertical endplates.
    car.chassis.append_box({1.22F, 0.14F, 0.0F}, {0.17F, 0.04F, 0.76F}, sec,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({1.16F, 0.18F, 0.0F}, {0.10F, 0.03F, 0.68F}, pri,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({1.20F, 0.23F, -0.75F}, {0.20F, 0.11F, 0.035F}, pri_dk,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({1.20F, 0.23F, 0.75F}, {0.20F, 0.11F, 0.035F}, pri_dk,
                           wope::box_face::kTopAndSides);

    // Central monocoque tub.
    car.chassis.append_tapered_box({-0.06F, 0.30F, 0.0F}, {0.66F, 0.15F, 0.30F},
                                   {0.58F, 0.15F, 0.23F}, 0.15F, pri,
                                   wope::box_face::kTopAndSides);

    // Sculpted sidepods (left & right) with dark radiator intakes on +X face.
    for (wope::f32 side : {-1.0F, 1.0F}) {
        car.chassis.append_tapered_box({-0.16F, 0.27F, side * 0.44F}, {0.50F, 0.12F, 0.21F},
                                       {0.42F, 0.10F, 0.15F}, 0.12F, pri,
                                       wope::box_face::kTopAndSides);
        // Sidepod accent stripe.
        car.chassis.append_box({-0.16F, 0.395F, side * 0.43F}, {0.36F, 0.022F, 0.07F}, sec,
                               wope::box_face::kTopAndSides);
        // Radiator intake dark scoop.
        car.chassis.append_box({0.34F, 0.28F, side * 0.44F}, {0.03F, 0.085F, 0.13F}, carbon,
                               wope::box_face::kTopAndSides);
        // Suspension wishbones (front & rear).
        car.chassis.append_box({0.78F, 0.22F, side * 0.40F}, {0.05F, 0.03F, 0.24F}, carbon_hi,
                               wope::box_face::kTopAndSides);
        car.chassis.append_box({-0.76F, 0.24F, side * 0.42F}, {0.055F, 0.032F, 0.26F}, carbon_hi,
                               wope::box_face::kTopAndSides);
    }

    // Engine cover, airbox intake, and dorsal shark fin.
    car.chassis.append_tapered_box({-0.54F, 0.47F, 0.0F}, {0.42F, 0.11F, 0.18F},
                                   {0.34F, 0.08F, 0.10F}, 0.11F, pri,
                                   wope::box_face::kTopAndSides);
    car.chassis.append_box({-0.22F, 0.57F, 0.0F}, {0.08F, 0.065F, 0.085F}, carbon,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({-0.66F, 0.56F, 0.0F}, {0.28F, 0.085F, 0.03F}, sec,
                           wope::box_face::kTopAndSides);

    // Cockpit tub + Halo safety arch (driver helmet is now articulated separately!).
    car.chassis.append_box({0.08F, 0.44F, 0.0F}, {0.22F, 0.035F, 0.17F}, carbon,
                           wope::box_face::kTopAndSides);
    // Halo central pillar + left/right hoop.
    car.chassis.append_box({0.26F, 0.52F, 0.0F}, {0.035F, 0.095F, 0.03F}, carbon_hi,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({0.06F, 0.60F, -0.15F}, {0.21F, 0.025F, 0.028F}, carbon_hi,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({0.06F, 0.60F, 0.15F}, {0.21F, 0.025F, 0.028F}, carbon_hi,
                           wope::box_face::kTopAndSides);

    // Rear wing central swan-neck pylon, lower mainplane, twin endplates, and rear crash box housing.
    car.chassis.append_box({-1.08F, 0.34F, 0.0F}, {0.05F, 0.18F, 0.04F}, carbon_hi,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({-1.14F, 0.51F, 0.0F}, {0.15F, 0.034F, 0.62F}, sec,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({-1.15F, 0.49F, -0.63F}, {0.20F, 0.18F, 0.035F}, pri_dk,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({-1.15F, 0.49F, 0.63F}, {0.20F, 0.18F, 0.035F}, pri_dk,
                           wope::box_face::kTopAndSides);
    car.chassis.append_box({-1.20F, 0.24F, 0.0F}, {0.04F, 0.065F, 0.08F}, carbon,
                           wope::box_face::kTopAndSides);

    // Articulated DRS rear wing flap (pivoted at local origin = upper rear hinge at (-1.18, 0.63, 0)).
    car.rear_wing_flap.append_box({-0.05F, 0.01F, 0.0F}, {0.115F, 0.028F, 0.59F}, pri,
                                  wope::box_face::kAll);
    car.rear_wing_flap.append_box({-0.02F, 0.032F, 0.0F}, {0.045F, 0.012F, 0.56F}, sec,
                                  wope::box_face::kTopAndSides);
    car.rear_wing_flap.append_box({0.02F, 0.005F, 0.0F}, {0.035F, 0.025F, 0.035F}, carbon_hi,
                                  wope::box_face::kTopAndSides);

    // Articulated driver helmet + metallic visor + top racing crest (pivoted at neck center (0.02, 0.55, 0)).
    car.driver_helmet.append_octahedron({0.0F, 0.0F, 0.0F}, {0.145F, 0.125F, 0.135F},
                                        driver.helmet_color);
    car.driver_helmet.append_box({0.095F, 0.0F, 0.0F}, {0.058F, 0.048F, 0.098F}, visor,
                                 wope::box_face::kTopAndSides);
    car.driver_helmet.append_box({-0.01F, 0.095F, 0.0F}, {0.085F, 0.024F, 0.034F}, sec,
                                 wope::box_face::kTopAndSides);

    // Emissive rear rain / ERS / braking LED pod (placed at (-1.245, 0.24, 0) on the crash box).
    car.rear_light.append_box({0.0F, 0.0F, 0.0F}, {0.032F, 0.055F, 0.068F}, tail_red,
                              wope::box_face::kAll);

    // Emissive glowing hot brake rotor disc (built with append_ring_xz rotated into wheel XY plane,
    // with hot yellow-orange core slightly proud along +Z so it faces outward from whichever wheel face it mounts on).
    {
        wope::Mesh3D ring_xz{};
        ring_xz.append_ring_xz({0.0F, 0.0F, 0.0F}, 0.075F, 0.175F, 10, {255U, 118U, 24U, 255U});
        ring_xz.append_ring_xz({0.0F, 0.008F, 0.0F}, 0.105F, 0.155F, 10, {255U, 224U, 102U, 255U});
        car.brake_glow.append_mesh(ring_xz, wope::mat4_rotation_x(kPi * 0.5F));
    }

    // 3D wheels (front slightly narrower, rear wider).
    const wope::Color tire_col{26U, 28U, 34U, 255U};
    const wope::Color rim_col{214U, 222U, 232U, 255U};
    append_cylinder_z(car.wheel_front, {0.0F, 0.0F, 0.0F}, 0.25F, 0.26F, 10U, tire_col, rim_col);
    append_cylinder_z(car.wheel_rear, {0.0F, 0.0F, 0.0F}, 0.28F, 0.33F, 10U, tire_col, rim_col);

    // Nozzle-pivoted ERS / backfire exhaust plume extending backward along -X from local origin.
    car.ers_flame.append_octahedron({-0.36F, 0.0F, 0.0F}, {0.42F, 0.135F, 0.155F},
                                    {68U, 232U, 255U, 255U});
    car.ers_flame.append_octahedron({-0.22F, 0.0F, 0.0F}, {0.25F, 0.09F, 0.10F},
                                    {255U, 236U, 124U, 255U});

    // Charred wreck mesh for exploded DNF cars.
    const wope::Color char_a{34U, 32U, 36U, 255U};
    const wope::Color char_b{56U, 50U, 52U, 255U};
    const wope::Color ember{238U, 88U, 24U, 255U};
    car.wreck.append_box({0.0F, 0.16F, 0.0F}, {0.95F, 0.12F, 0.42F}, char_a,
                         wope::box_face::kTopAndSides);
    car.wreck.append_tapered_box({-0.25F, 0.32F, 0.05F}, {0.45F, 0.10F, 0.26F},
                                 {0.30F, 0.08F, 0.16F}, 0.10F, char_b,
                                 wope::box_face::kTopAndSides);
    car.wreck.append_box({0.15F, 0.28F, -0.05F}, {0.22F, 0.04F, 0.16F}, ember,
                         wope::box_face::kTopAndSides);

    return car;
}

void build_grandstand_meshes(wope::Mesh3D& structure, wope::Mesh3D& tiers) {
    // Normalized footprint [-1, +1] in X (along track) and [-1, +1] in Z (depth, -Z faces track).
    const wope::Color concrete{184U, 190U, 200U, 255U};
    const wope::Color concrete_dk{118U, 124U, 134U, 255U};
    const wope::Color roof_col{236U, 240U, 246U, 255U};
    const wope::Color red_trim{222U, 36U, 34U, 255U};

    // Concrete base + rear backwall.
    structure.append_box({0.0F, 0.25F, 0.0F}, {1.0F, 0.25F, 0.95F}, concrete_dk,
                         wope::box_face::kTopAndSides);
    structure.append_box({0.0F, 1.55F, 0.85F}, {1.0F, 1.30F, 0.14F}, concrete,
                         wope::box_face::kTopAndSides);

    // 4 stepped spectator tiers rising toward +Z (textured with grandstand crowd ONLY here!).
    for (int step = 0; step < 4; ++step) {
        const wope::f32 f = static_cast<wope::f32>(step);
        const wope::f32 y = 0.55F + f * 0.42F;
        const wope::f32 z = -0.58F + f * 0.42F;
        tiers.append_box({0.0F, y, z}, {0.96F, 0.22F, 0.24F}, {255U, 255U, 255U, 255U},
                         wope::box_face::kTopAndSides, {2.0F, 1.0F});
    }

    // Sloped sun-canopy roof (recessed slightly so lower spectator rows remain visible from top-down!).
    structure.append_box({0.0F, 2.95F, 0.34F}, {1.04F, 0.12F, 0.64F}, roof_col,
                         wope::box_face::kTopAndSides);
    structure.append_box({0.0F, 2.95F, -0.32F}, {1.04F, 0.16F, 0.05F}, red_trim,
                         wope::box_face::kTopAndSides);
    for (wope::f32 sx : {-0.92F, 0.0F, 0.92F}) {
        structure.append_box({sx, 1.65F, 0.78F}, {0.07F, 1.30F, 0.07F}, concrete_dk,
                             wope::box_face::kTopAndSides);
    }
}

void build_pit_garage_meshes(wope::Mesh3D& walls, wope::Mesh3D& roof) {
    // Textured garage bay doors on the side walls only.
    walls.append_box({0.0F, 0.95F, 0.0F}, {1.0F, 0.95F, 0.85F}, {255U, 255U, 255U, 255U},
                     wope::box_face::kPosZ | wope::box_face::kNegZ | wope::box_face::kPosX |
                         wope::box_face::kNegX,
                     {2.0F, 1.0F});
    // Clean untextured roof deck with F1 red fascia stripe + glass timing tower.
    roof.append_box({0.0F, 1.98F, 0.0F}, {1.06F, 0.12F, 0.95F}, {228U, 232U, 240U, 255U},
                    wope::box_face::kTopAndSides);
    roof.append_box({0.0F, 2.04F, -0.92F}, {1.06F, 0.10F, 0.08F}, {222U, 36U, 34U, 255U},
                    wope::box_face::kTopAndSides);
    roof.append_box({0.45F, 2.45F, 0.15F}, {0.28F, 0.42F, 0.34F}, {64U, 82U, 108U, 255U},
                    wope::box_face::kTopAndSides);
    roof.append_box({-0.42F, 2.22F, 0.10F}, {0.26F, 0.14F, 0.24F}, {168U, 176U, 188U, 255U},
                    wope::box_face::kTopAndSides);
}

[[nodiscard]] wope::Mesh3D build_bridge_pylon_mesh() {
    wope::Mesh3D m{};
    m.append_box({0.0F, 1.25F, 0.0F}, {0.42F, 1.45F, 0.42F}, {212U, 46U, 38U, 255U},
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 2.85F, 0.0F}, {0.34F, 0.45F, 0.34F}, {238U, 242U, 248U, 255U},
                 wope::box_face::kTopAndSides);
    m.append_octahedron({0.0F, 3.42F, 0.0F}, {0.22F, 0.22F, 0.22F}, {252U, 214U, 64U, 255U});
    return m;
}

[[nodiscard]] wope::Mesh3D build_oak_tree_mesh() {
    wope::Mesh3D m{};
    m.append_cylinder({0.0F, 0.65F, 0.0F}, 0.22F, 1.30F, 6U, {118U, 78U, 44U, 255U}, false, false);
    m.append_octahedron({0.0F, 1.75F, 0.0F}, {1.05F, 0.88F, 1.05F}, {54U, 134U, 54U, 255U});
    m.append_octahedron({-0.42F, 1.55F, 0.30F}, {0.62F, 0.56F, 0.62F}, {42U, 114U, 44U, 255U});
    m.append_octahedron({0.38F, 1.92F, -0.24F}, {0.64F, 0.58F, 0.64F}, {78U, 166U, 68U, 255U});
    return m;
}

[[nodiscard]] wope::Mesh3D build_pine_tree_mesh(bool snow_capped) {
    wope::Mesh3D m{};
    const wope::Color c0 = snow_capped ? wope::Color{44U, 94U, 72U, 255U}
                                       : wope::Color{32U, 88U, 44U, 255U};
    const wope::Color c1 = snow_capped ? wope::Color{174U, 206U, 224U, 255U}
                                       : wope::Color{46U, 118U, 56U, 255U};
    const wope::Color c2 = snow_capped ? wope::Color{240U, 248U, 255U, 255U}
                                       : wope::Color{66U, 146U, 72U, 255U};
    m.append_cylinder({0.0F, 0.45F, 0.0F}, 0.18F, 0.90F, 6U, {98U, 66U, 38U, 255U}, false, false);
    m.append_tapered_box({0.0F, 1.15F, 0.0F}, {0.95F, 0.50F, 0.95F}, {0.42F, 0.50F, 0.42F}, 0.50F,
                         c0, wope::box_face::kTopAndSides);
    m.append_tapered_box({0.0F, 2.00F, 0.0F}, {0.72F, 0.48F, 0.72F}, {0.24F, 0.48F, 0.24F}, 0.48F,
                         c1, wope::box_face::kTopAndSides);
    m.append_tapered_box({0.0F, 2.75F, 0.0F}, {0.42F, 0.42F, 0.42F}, {0.06F, 0.42F, 0.06F}, 0.42F,
                         c2, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_palm_tree_mesh() {
    wope::Mesh3D m{};
    // Slightly curved segmented trunk.
    m.append_cylinder({0.0F, 0.55F, 0.0F}, 0.20F, 1.10F, 6U, {138U, 94U, 50U, 255U}, false, false);
    m.append_cylinder({0.14F, 1.50F, 0.08F}, 0.16F, 1.00F, 6U, {154U, 108U, 58U, 255U}, false,
                      false);
    m.append_cylinder({0.26F, 2.35F, 0.14F}, 0.13F, 0.85F, 6U, {164U, 118U, 64U, 255U}, true,
                      false);
    // 6 arched tropical fronds radiating from crown.
    const wope::Vec3 crown{0.26F, 2.78F, 0.14F};
    for (int f = 0; f < 6; ++f) {
        const wope::f32 ang = static_cast<wope::f32>(f) * (kTwoPi / 6.0F);
        const wope::Vec2 dir{std::cos(ang), std::sin(ang)};
        const wope::Vec2 a{crown.x, crown.z};
        const wope::Vec2 mid = a + dir * 0.72F;
        const wope::Vec2 tip = a + dir * 1.38F;
        append_oriented_wall_xz(m, a, mid, 0.18F, crown.y - 0.06F, crown.y + 0.08F,
                                {48U, 146U, 52U, 255U}, {86U, 184U, 64U, 255U}, false);
        append_oriented_wall_xz(m, mid, tip, 0.12F, crown.y - 0.34F, crown.y - 0.12F,
                                {62U, 164U, 58U, 255U}, {108U, 198U, 72U, 255U}, true);
    }
    return m;
}

[[nodiscard]] wope::Mesh3D build_cactus_mesh() {
    wope::Mesh3D m{};
    const wope::Color green{56U, 148U, 72U, 255U};
    const wope::Color green_hi{78U, 174U, 86U, 255U};
    m.append_box({0.0F, 1.15F, 0.0F}, {0.24F, 1.15F, 0.24F}, green, wope::box_face::kTopAndSides);
    m.append_box({-0.52F, 1.10F, 0.0F}, {0.32F, 0.16F, 0.16F}, green_hi,
                 wope::box_face::kTopAndSides);
    m.append_box({-0.72F, 1.52F, 0.0F}, {0.16F, 0.42F, 0.16F}, green_hi,
                 wope::box_face::kTopAndSides);
    m.append_box({0.50F, 0.88F, 0.0F}, {0.30F, 0.16F, 0.16F}, green_hi,
                 wope::box_face::kTopAndSides);
    m.append_box({0.68F, 1.34F, 0.0F}, {0.16F, 0.48F, 0.16F}, green_hi,
                 wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_city_tower_shaft_mesh() {
    wope::Mesh3D m{};
    // Side walls only textured with skyscraper glass windows.
    m.append_box({0.0F, 2.15F, 0.0F}, {0.95F, 2.15F, 0.95F}, {255U, 255U, 255U, 255U},
                 wope::box_face::kPosZ | wope::box_face::kNegZ | wope::box_face::kPosX |
                     wope::box_face::kNegX,
                 {2.0F, 4.0F});
    return m;
}

[[nodiscard]] wope::Mesh3D build_city_tower_roof_mesh(bool helipad) {
    wope::Mesh3D m{};
    // Clean concrete roof slab + parapet rim.
    m.append_box({0.0F, 4.38F, 0.0F}, {1.00F, 0.12F, 1.00F}, {198U, 206U, 218U, 255U},
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 4.50F, 0.0F}, {0.86F, 0.03F, 0.86F}, {112U, 122U, 138U, 255U},
                 wope::box_face::kTopAndSides);
    if (helipad) {
        m.append_cylinder({0.0F, 4.58F, 0.0F}, 0.62F, 0.10F, 10U, {58U, 66U, 78U, 255U}, true,
                          false);
        m.append_box({-0.24F, 4.65F, 0.0F}, {0.06F, 0.03F, 0.30F}, {248U, 212U, 64U, 255U},
                     wope::box_face::kTopAndSides);
        m.append_box({0.24F, 4.65F, 0.0F}, {0.06F, 0.03F, 0.30F}, {248U, 212U, 64U, 255U},
                     wope::box_face::kTopAndSides);
        m.append_box({0.0F, 4.65F, 0.0F}, {0.24F, 0.03F, 0.06F}, {248U, 212U, 64U, 255U},
                     wope::box_face::kTopAndSides);
    } else {
        m.append_box({-0.12F, 4.84F, -0.08F}, {0.48F, 0.34F, 0.44F}, {132U, 166U, 198U, 255U},
                     wope::box_face::kTopAndSides);
        m.append_box({0.42F, 4.68F, 0.38F}, {0.22F, 0.18F, 0.22F}, {172U, 178U, 188U, 255U},
                     wope::box_face::kTopAndSides);
        m.append_cylinder({-0.12F, 5.58F, -0.08F}, 0.05F, 0.90F, 5U, {226U, 232U, 240U, 255U},
                          true, false);
    }
    return m;
}

[[nodiscard]] wope::Mesh3D build_village_cottage_mesh() {
    wope::Mesh3D m{};
    m.append_box({0.0F, 0.72F, 0.0F}, {0.92F, 0.72F, 0.82F}, {238U, 230U, 210U, 255U},
                 wope::box_face::kTopAndSides);
    // Pitched gabled roof (tapered box).
    m.append_tapered_box({0.0F, 1.88F, 0.0F}, {1.04F, 0.48F, 0.94F}, {0.96F, 0.48F, 0.08F}, 0.48F,
                         {196U, 78U, 48U, 255U}, wope::box_face::kTopAndSides);
    // Stone chimney.
    m.append_box({0.54F, 2.28F, -0.34F}, {0.16F, 0.44F, 0.16F}, {132U, 124U, 118U, 255U},
                 wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_beach_hut_mesh() {
    wope::Mesh3D m{};
    // Four bamboo stilts + open wood floor + conical thatched roof.
    for (wope::f32 sx : {-0.58F, 0.58F}) {
        for (wope::f32 sz : {-0.58F, 0.58F}) {
            m.append_cylinder({sx, 0.62F, sz}, 0.09F, 1.24F, 5U, {136U, 96U, 52U, 255U}, false,
                              false);
        }
    }
    m.append_box({0.0F, 0.22F, 0.0F}, {0.72F, 0.10F, 0.72F}, {168U, 122U, 68U, 255U},
                 wope::box_face::kTopAndSides);
    m.append_tapered_box({0.0F, 1.56F, 0.0F}, {1.08F, 0.42F, 1.08F}, {0.14F, 0.42F, 0.14F}, 0.42F,
                         {222U, 178U, 88U, 255U}, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_desert_mesa_mesh() {
    wope::Mesh3D m{};
    m.append_tapered_box({0.0F, 0.65F, 0.0F}, {1.05F, 0.65F, 1.00F}, {0.88F, 0.65F, 0.84F}, 0.65F,
                         {162U, 78U, 46U, 255U}, wope::box_face::kTopAndSides);
    m.append_tapered_box({0.0F, 1.75F, 0.0F}, {0.82F, 0.50F, 0.78F}, {0.66F, 0.50F, 0.64F}, 0.50F,
                         {194U, 106U, 60U, 255U}, wope::box_face::kTopAndSides);
    m.append_tapered_box({0.0F, 2.50F, 0.0F}, {0.60F, 0.28F, 0.56F}, {0.52F, 0.28F, 0.48F}, 0.28F,
                         {222U, 138U, 82U, 255U}, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_mountain_peak_mesh() {
    wope::Mesh3D m{};
    m.append_tapered_box({0.0F, 1.15F, 0.0F}, {1.10F, 1.15F, 1.10F}, {0.52F, 1.15F, 0.52F}, 1.15F,
                         {106U, 114U, 128U, 255U}, wope::box_face::kTopAndSides);
    m.append_tapered_box({0.0F, 3.05F, 0.0F}, {0.54F, 0.85F, 0.54F}, {0.06F, 0.85F, 0.06F}, 0.85F,
                         {236U, 244U, 252U, 255U}, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_volcano_spire_mesh() {
    wope::Mesh3D m{};
    m.append_tapered_box({0.0F, 1.25F, 0.0F}, {0.95F, 1.25F, 0.95F}, {0.40F, 1.25F, 0.40F}, 1.25F,
                         {52U, 42U, 48U, 255U}, wope::box_face::kTopAndSides);
    m.append_tapered_box({0.0F, 2.95F, 0.0F}, {0.42F, 0.65F, 0.42F}, {0.08F, 0.65F, 0.08F}, 0.65F,
                         {34U, 28U, 34U, 255U}, wope::box_face::kTopAndSides);
    // Glowing lava vein crevice.
    m.append_box({0.0F, 1.40F, 0.56F}, {0.10F, 0.95F, 0.10F}, {252U, 112U, 28U, 255U},
                 wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_cloud_puff_mesh() {
    wope::Mesh3D m{};
    m.append_octahedron({0.0F, 0.78F, 0.0F}, {0.96F, 0.68F, 0.88F}, {252U, 253U, 255U, 255U});
    m.append_octahedron({-0.68F, 0.58F, 0.16F}, {0.66F, 0.52F, 0.64F}, {234U, 242U, 254U, 255U});
    m.append_octahedron({0.66F, 0.60F, -0.14F}, {0.68F, 0.54F, 0.64F}, {238U, 246U, 255U, 255U});
    return m;
}

[[nodiscard]] wope::Mesh3D build_planet_body_mesh() {
    wope::Mesh3D m{};
    m.append_octahedron({0.0F, 1.55F, 0.0F}, {1.02F, 1.02F, 1.02F}, {255U, 255U, 255U, 255U});
    return m;
}

[[nodiscard]] wope::Mesh3D build_planet_ring_mesh() {
    wope::Mesh3D m{};
    const wope::u32 segs = 14U;
    const wope::f32 r_in = 1.25F;
    const wope::f32 r_out = 1.78F;
    const wope::f32 y = 1.55F;
    for (wope::u32 i = 0U; i < segs; ++i) {
        const wope::f32 a0 = (static_cast<wope::f32>(i) / static_cast<wope::f32>(segs)) * kTwoPi;
        const wope::f32 a1 =
            (static_cast<wope::f32>(i + 1U) / static_cast<wope::f32>(segs)) * kTwoPi;
        const wope::f32 c0 = std::cos(a0);
        const wope::f32 s0 = std::sin(a0);
        const wope::f32 c1 = std::cos(a1);
        const wope::f32 s1 = std::sin(a1);
        const wope::Color col = (i & 1U) == 0U ? wope::Color{242U, 226U, 178U, 255U}
                                               : wope::Color{214U, 196U, 152U, 255U};
        m.append_quad(
            wope::Vertex3D{.position = {c0 * r_in, y + s0 * 0.22F, s0 * r_in},
                           .normal = {0.0F, 1.0F, 0.0F},
                           .color = col},
            wope::Vertex3D{.position = {c0 * r_out, y + s0 * 0.30F, s0 * r_out},
                           .normal = {0.0F, 1.0F, 0.0F},
                           .color = col},
            wope::Vertex3D{.position = {c1 * r_out, y + s1 * 0.30F, s1 * r_out},
                           .normal = {0.0F, 1.0F, 0.0F},
                           .color = col},
            wope::Vertex3D{.position = {c1 * r_in, y + s1 * 0.22F, s1 * r_in},
                           .normal = {0.0F, 1.0F, 0.0F},
                           .color = col});
    }
    return m;
}

[[nodiscard]] wope::Mesh3D build_park_fountain_mesh() {
    wope::Mesh3D m{};
    m.append_cylinder({0.0F, 0.24F, 0.0F}, 0.95F, 0.48F, 10U, {206U, 204U, 194U, 255U}, true,
                      false);
    m.append_cylinder({0.0F, 0.46F, 0.0F}, 0.78F, 0.08F, 10U, {58U, 174U, 214U, 255U}, true, false);
    m.append_cylinder({0.0F, 0.78F, 0.0F}, 0.22F, 0.64F, 8U, {222U, 220U, 212U, 255U}, true, false);
    m.append_cylinder({0.0F, 0.88F, 0.0F}, 0.44F, 0.12F, 8U, {212U, 210U, 202U, 255U}, true, false);
    return m;
}

[[nodiscard]] wope::Mesh3D build_park_fountain_spray_mesh() {
    wope::Mesh3D m{};
    // Central bubbling plume + 6 arcing splash droplets around local origin (placed at y = 1.12).
    m.append_octahedron({0.0F, 0.24F, 0.0F}, {0.22F, 0.36F, 0.22F}, {214U, 242U, 255U, 255U});
    m.append_octahedron({0.0F, 0.56F, 0.0F}, {0.14F, 0.22F, 0.14F}, {244U, 252U, 255U, 255U});
    for (int i = 0; i < 6; ++i) {
        const wope::f32 a = static_cast<wope::f32>(i) * (kTwoPi / 6.0F);
        const wope::f32 ca = std::cos(a);
        const wope::f32 sa = std::sin(a);
        m.append_octahedron({ca * 0.34F, 0.28F, sa * 0.34F}, {0.09F, 0.13F, 0.09F},
                            {176U, 232U, 255U, 255U});
        m.append_octahedron({ca * 0.56F, -0.06F, sa * 0.56F}, {0.08F, 0.11F, 0.08F},
                            {224U, 246U, 255U, 255U});
    }
    return m;
}

[[nodiscard]] wope::Mesh3D build_park_flowerbed_mesh() {
    wope::Mesh3D m{};
    m.append_cylinder({0.0F, 0.14F, 0.0F}, 0.92F, 0.28F, 8U, {46U, 114U, 50U, 255U}, true, false);
    for (int i = 0; i < 5; ++i) {
        const wope::f32 a = static_cast<wope::f32>(i) * (kTwoPi / 5.0F);
        m.append_octahedron({std::cos(a) * 0.46F, 0.36F, std::sin(a) * 0.46F},
                            {0.18F, 0.14F, 0.18F}, {255U, 255U, 255U, 255U});
    }
    return m;
}

[[nodiscard]] wope::Mesh3D build_beach_umbrella_mesh() {
    wope::Mesh3D m{};
    // Pole + octagonal striped canopy tinted by variant.
    m.append_cylinder({0.0F, 0.72F, 0.0F}, 0.06F, 1.44F, 5U, {218U, 198U, 152U, 255U}, false,
                      false);
    m.append_tapered_box({0.0F, 1.44F, 0.0F}, {0.92F, 0.22F, 0.92F}, {0.10F, 0.22F, 0.10F}, 0.22F,
                         {255U, 255U, 255U, 255U}, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_windmill_tower_mesh() {
    wope::Mesh3D m{};
    m.append_cylinder({0.0F, 1.15F, 0.0F}, 0.62F, 2.30F, 8U, {236U, 230U, 214U, 255U}, true, false);
    m.append_tapered_box({0.0F, 2.65F, 0.0F}, {0.68F, 0.42F, 0.68F}, {0.12F, 0.42F, 0.12F}, 0.42F,
                         {192U, 78U, 48U, 255U}, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_windmill_sails_mesh() {
    wope::Mesh3D m{};
    const wope::Color sail{244U, 234U, 202U, 255U};
    const wope::Color hub{118U, 78U, 42U, 255U};
    m.append_box({0.0F, 0.0F, 0.0F}, {0.18F, 0.18F, 0.18F}, hub, wope::box_face::kAll);
    m.append_box({0.0F, 0.0F, 0.0F}, {1.65F, 0.16F, 0.06F}, sail, wope::box_face::kAll);
    m.append_box({0.0F, 0.0F, 0.0F}, {0.16F, 1.65F, 0.06F}, sail, wope::box_face::kAll);
    return m;
}

[[nodiscard]] wope::Mesh3D build_lighthouse_mesh() {
    wope::Mesh3D m{};
    m.append_cylinder({0.0F, 0.60F, 0.0F}, 0.68F, 1.20F, 8U, {242U, 244U, 248U, 255U}, true, false);
    m.append_cylinder({0.0F, 1.75F, 0.0F}, 0.56F, 1.10F, 8U, {218U, 42U, 38U, 255U}, true, false);
    m.append_cylinder({0.0F, 2.75F, 0.0F}, 0.46F, 0.90F, 8U, {242U, 244U, 248U, 255U}, true, false);
    // Gallery deck rim + red lantern roof (emissive lamp & rotating beam drawn separately).
    m.append_cylinder({0.0F, 3.22F, 0.0F}, 0.54F, 0.08F, 8U, {54U, 60U, 72U, 255U}, true, false);
    m.append_tapered_box({0.0F, 3.92F, 0.0F}, {0.46F, 0.25F, 0.46F}, {0.06F, 0.25F, 0.06F}, 0.25F,
                         {218U, 42U, 38U, 255U}, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_lighthouse_lamp_mesh() {
    wope::Mesh3D m{};
    m.append_cylinder({0.0F, 3.48F, 0.0F}, 0.36F, 0.48F, 8U, {255U, 244U, 152U, 255U}, true, false);
    return m;
}

[[nodiscard]] wope::Mesh3D build_lighthouse_beam_mesh() {
    // Rotating golden beacon cone sweeping outward along +X (apex at origin, wide beam along +X).
    wope::Mesh3D raw{};
    raw.append_cone({0.0F, 0.0F, 0.0F}, 1.35F, 5.4F, 8, {255U, 242U, 148U, 255U}, false);
    wope::Mesh3D m{};
    const wope::Mat4 orient =
        wope::mat4_rotation_z(kPi * 0.5F) * wope::mat4_translation({0.0F, -5.4F, 0.0F});
    m.append_mesh(raw, orient);
    return m;
}

[[nodiscard]] wope::Mesh3D build_volcano_vent_mesh() {
    wope::Mesh3D m{};
    m.append_tapered_box({0.0F, 0.42F, 0.0F}, {0.96F, 0.42F, 0.96F}, {0.62F, 0.42F, 0.62F}, 0.42F,
                         {48U, 38U, 42U, 255U}, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_volcano_vent_lava_mesh() {
    wope::Mesh3D m{};
    m.append_cylinder({0.0F, 0.86F, 0.0F}, 0.48F, 0.12F, 8U, {244U, 84U, 24U, 255U}, true, false);
    m.append_cylinder({0.0F, 0.94F, 0.0F}, 0.25F, 0.09F, 8U, {255U, 228U, 88U, 255U}, true, false);
    return m;
}

[[nodiscard]] wope::Mesh3D build_cloud_temple_mesh() {
    wope::Mesh3D m{};
    m.append_cylinder({0.0F, 0.20F, 0.0F}, 0.96F, 0.40F, 8U, {244U, 248U, 255U, 255U}, true, false);
    for (int i = 0; i < 4; ++i) {
        const wope::f32 a = static_cast<wope::f32>(i) * (kTwoPi / 4.0F) + 0.785F;
        m.append_cylinder({std::cos(a) * 0.62F, 0.98F, std::sin(a) * 0.62F}, 0.12F, 1.25F, 6U,
                          {248U, 250U, 255U, 255U}, false, false);
    }
    m.append_octahedron({0.0F, 1.98F, 0.0F}, {0.82F, 0.68F, 0.82F}, {250U, 206U, 64U, 255U});
    return m;
}

[[nodiscard]] wope::Mesh3D build_asteroid_mesh() {
    wope::Mesh3D m{};
    m.append_octahedron({0.0F, 1.25F, 0.0F}, {0.82F, 0.66F, 0.78F}, {112U, 108U, 136U, 255U});
    m.append_octahedron({0.38F, 1.05F, 0.28F}, {0.42F, 0.36F, 0.42F}, {84U, 80U, 106U, 255U});
    return m;
}

[[nodiscard]] wope::Mesh3D build_igloo_mesh() {
    wope::Mesh3D m{};
    m.append_octahedron({0.0F, 0.56F, 0.0F}, {0.88F, 0.66F, 0.88F}, {238U, 248U, 255U, 255U});
    m.append_box({0.78F, 0.32F, 0.0F}, {0.32F, 0.32F, 0.30F}, {204U, 226U, 246U, 255U},
                 wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_alpine_chalet_mesh() {
    wope::Mesh3D m{};
    m.append_box({0.0F, 0.62F, 0.0F}, {0.84F, 0.62F, 0.74F}, {148U, 102U, 62U, 255U},
                 wope::box_face::kTopAndSides);
    m.append_tapered_box({0.0F, 1.64F, 0.0F}, {0.98F, 0.44F, 0.88F}, {0.90F, 0.44F, 0.08F}, 0.44F,
                         {240U, 248U, 255U, 255U}, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_boulder_mesh() {
    wope::Mesh3D m{};
    m.append_octahedron({0.0F, 0.44F, 0.0F}, {0.86F, 0.52F, 0.78F}, {114U, 118U, 116U, 255U});
    m.append_octahedron({0.32F, 0.34F, 0.28F}, {0.48F, 0.36F, 0.44F}, {84U, 134U, 72U, 255U});
    return m;
}

void build_destructible_meshes(F1AssetLibrary3D& lib) {
    // 0: Traffic cone (orange & white).
    lib.prop_cone.append_box({0.0F, 0.06F, 0.0F}, {0.28F, 0.06F, 0.28F}, {252U, 118U, 24U, 255U},
                             wope::box_face::kTopAndSides);
    lib.prop_cone.append_tapered_box({0.0F, 0.38F, 0.0F}, {0.22F, 0.26F, 0.22F},
                                     {0.06F, 0.26F, 0.06F}, 0.26F, {252U, 122U, 24U, 255U},
                                     wope::box_face::kTopAndSides);
    lib.prop_cone.append_box({0.0F, 0.36F, 0.0F}, {0.16F, 0.07F, 0.16F}, {246U, 248U, 252U, 255U},
                             wope::box_face::kTopAndSides);

    // 1: Red/white foam brake bollard.
    lib.prop_bollard.append_cylinder({0.0F, 0.24F, 0.0F}, 0.24F, 0.48F, 6U,
                                     {226U, 44U, 38U, 255U}, true, false);
    lib.prop_bollard.append_cylinder({0.0F, 0.54F, 0.0F}, 0.22F, 0.20F, 6U,
                                     {246U, 248U, 252U, 255U}, true, false);

    // 2: Wooden crate.
    lib.prop_crate.append_box({0.0F, 0.34F, 0.0F}, {0.36F, 0.34F, 0.36F}, {174U, 122U, 66U, 255U},
                              wope::box_face::kTopAndSides);
    lib.prop_crate.append_box({0.0F, 0.35F, 0.0F}, {0.38F, 0.08F, 0.38F}, {126U, 86U, 44U, 255U},
                              wope::box_face::kTopAndSides);

    // 3: Theme cluster (white base tinted per theme at draw time).
    lib.prop_cluster.append_octahedron({0.0F, 0.30F, 0.0F}, {0.34F, 0.30F, 0.34F},
                                       {255U, 255U, 255U, 255U});
    lib.prop_cluster.append_octahedron({0.20F, 0.24F, -0.16F}, {0.22F, 0.22F, 0.22F},
                                       {222U, 222U, 222U, 255U});

    // 4: Stacked F1 rubber tire barrier (3 stacked tires with crisp red/white compound sidewall rings).
    const wope::Color rubber_a{28U, 30U, 36U, 255U};
    const wope::Color rubber_b{42U, 46U, 54U, 255U};
    const wope::Color tire_red{228U, 46U, 38U, 255U};
    const wope::Color tire_wht{242U, 246U, 250U, 255U};
    lib.prop_tire_stack.append_cylinder({0.0F, 0.12F, 0.0F}, 0.42F, 0.22F, 10U, rubber_a, true,
                                        false);
    lib.prop_tire_stack.append_cylinder({0.02F, 0.34F, -0.02F}, 0.41F, 0.22F, 10U, rubber_b, true,
                                        false);
    lib.prop_tire_stack.append_cylinder({-0.02F, 0.56F, 0.02F}, 0.40F, 0.22F, 10U, rubber_a, true,
                                        false);
    lib.prop_tire_stack.append_ring_xz({-0.02F, 0.68F, 0.02F}, 0.20F, 0.34F, 10, tire_red);
    lib.prop_tire_stack.append_ring_xz({-0.02F, 0.685F, 0.02F}, 0.14F, 0.19F, 10, tire_wht);

    // 5: Colorful F1 sponsor / chevron braking board on twin posts.
    const wope::Color post_col{184U, 192U, 204U, 255U};
    lib.prop_sponsor_board.append_box({-0.44F, 0.36F, 0.0F}, {0.045F, 0.36F, 0.045F}, post_col,
                                      wope::box_face::kTopAndSides);
    lib.prop_sponsor_board.append_box({0.44F, 0.36F, 0.0F}, {0.045F, 0.36F, 0.045F}, post_col,
                                      wope::box_face::kTopAndSides);
    lib.prop_sponsor_board.append_box({0.0F, 0.46F, 0.0F}, {0.62F, 0.26F, 0.055F},
                                      {248U, 206U, 42U, 255U}, wope::box_face::kAll);
    lib.prop_sponsor_board.append_box({-0.30F, 0.46F, 0.0F}, {0.14F, 0.24F, 0.068F},
                                      {226U, 42U, 36U, 255U}, wope::box_face::kAll);
    lib.prop_sponsor_board.append_box({0.04F, 0.46F, 0.0F}, {0.14F, 0.24F, 0.068F},
                                      {244U, 246U, 252U, 255U}, wope::box_face::kAll);
    lib.prop_sponsor_board.append_box({0.38F, 0.46F, 0.0F}, {0.14F, 0.24F, 0.068F},
                                      {226U, 42U, 36U, 255U}, wope::box_face::kAll);

    // 6: Explosive red hazard fuel drum with yellow hazard stripe & steel rims.
    const wope::Color drum_red{218U, 36U, 32U, 255U};
    const wope::Color drum_rim{196U, 204U, 216U, 255U};
    const wope::Color drum_warn{252U, 212U, 46U, 255U};
    lib.prop_fuel_drum.append_cylinder({0.0F, 0.40F, 0.0F}, 0.31F, 0.80F, 10U, drum_red, true,
                                       false);
    lib.prop_fuel_drum.append_cylinder({0.0F, 0.40F, 0.0F}, 0.325F, 0.20F, 10U, drum_warn, false,
                                       false);
    lib.prop_fuel_drum.append_cylinder({0.0F, 0.77F, 0.0F}, 0.33F, 0.06F, 10U, drum_rim, true,
                                       false);
    lib.prop_fuel_drum.append_cylinder({0.0F, 0.05F, 0.0F}, 0.33F, 0.06F, 10U, drum_rim, false,
                                       false);
    lib.prop_fuel_drum.append_cylinder({0.10F, 0.83F, 0.0F}, 0.06F, 0.06F, 6U,
                                       {48U, 52U, 60U, 255U}, true, false);
}

void build_living_and_fx_meshes(F1AssetLibrary3D& lib) {
    // Goal spectator (white torso tinted by shirt_color + head).
    lib.spectator_body.append_box({0.0F, 0.28F, 0.0F}, {0.14F, 0.24F, 0.11F},
                                  {255U, 255U, 255U, 255U}, wope::box_face::kTopAndSides);
    lib.spectator_body.append_octahedron({0.0F, 0.64F, 0.0F}, {0.11F, 0.11F, 0.11F},
                                         {246U, 206U, 174U, 255U});

    // Spectator cheering flag pennant (tinted by accent_color).
    lib.spectator_flag.append_box({0.14F, 0.64F, 0.0F}, {0.025F, 0.32F, 0.025F},
                                  {226U, 226U, 232U, 255U}, wope::box_face::kTopAndSides);
    lib.spectator_flag.append_box({0.30F, 0.84F, 0.0F}, {0.16F, 0.11F, 0.025F},
                                  {255U, 255U, 255U, 255U}, wope::box_face::kTopAndSides);

    // Ambient bird body (+X forward) & wing.
    lib.bird_body.append_octahedron({0.0F, 0.0F, 0.0F}, {0.22F, 0.08F, 0.10F},
                                    {255U, 255U, 255U, 255U});
    lib.bird_body.append_box({0.22F, 0.0F, 0.0F}, {0.06F, 0.03F, 0.03F}, {252U, 186U, 42U, 255U},
                             wope::box_face::kTopAndSides);
    lib.bird_wing.append_box({0.0F, 0.0F, 0.18F}, {0.10F, 0.025F, 0.20F},
                             {255U, 255U, 255U, 255U}, wope::box_face::kTopAndSides);

    // Multi-lobe explosion fireball.
    lib.fireball_outer.append_octahedron({0.0F, 0.0F, 0.0F}, {1.0F, 0.92F, 1.0F},
                                         {255U, 118U, 24U, 255U});
    lib.fireball_outer.append_octahedron({0.42F, 0.28F, 0.22F}, {0.65F, 0.60F, 0.65F},
                                         {234U, 52U, 20U, 255U});
    lib.fireball_outer.append_octahedron({-0.38F, 0.22F, -0.32F}, {0.60F, 0.56F, 0.60F},
                                         {255U, 156U, 32U, 255U});
    lib.fireball_core.append_octahedron({0.0F, 0.08F, 0.0F}, {0.62F, 0.58F, 0.62F},
                                        {255U, 246U, 168U, 255U});

    // Reusable unit cube (particles / lights / bars) & sleek elongated tire skid quad.
    lib.unit_cube.append_box({0.0F, 0.0F, 0.0F}, {0.5F, 0.5F, 0.5F}, {255U, 255U, 255U, 255U},
                             wope::box_face::kAll);
    lib.skid_quad.append_plane_xz({0.0F, 0.0F, 0.0F}, {0.18F, 0.08F}, {255U, 255U, 255U, 255U});
}

[[nodiscard]] wope::Color tint_ground_for_weather(wope::Color c, f1_racer::WeatherType weather,
                                                  f1_racer::SurfaceType surface, bool is_ice_track,
                                                  wope::u32 x, wope::u32 y, wope::u32 h,
                                                  f1_racer::TrackTheme theme,
                                                  bool allow_puddles = true) noexcept {
    auto clamp_u8 = [](wope::i32 v) noexcept -> wope::u8 {
        return static_cast<wope::u8>(std::clamp(v, 0, 255));
    };

    if (weather == f1_racer::WeatherType::Sunshine) {
        if (theme == f1_racer::TrackTheme::Galaxy) {
            return {clamp_u8(static_cast<wope::i32>(c.r) + 4),
                    clamp_u8(static_cast<wope::i32>(c.g) + 3),
                    clamp_u8(static_cast<wope::i32>(c.b) + 8), 255U};
        }
        const wope::i32 dr = is_ice_track ? 4 : 8;
        const wope::i32 dg = is_ice_track ? 4 : 6;
        const wope::i32 db = is_ice_track ? 2 : -2;
        return {clamp_u8(static_cast<wope::i32>(c.r) + dr),
                clamp_u8(static_cast<wope::i32>(c.g) + dg),
                clamp_u8(static_cast<wope::i32>(c.b) + db), 255U};
    }

    if (weather == f1_racer::WeatherType::Cloudy) {
        return {clamp_u8((static_cast<wope::i32>(c.r) * 86) / 100),
                clamp_u8((static_cast<wope::i32>(c.g) * 89) / 100),
                clamp_u8((static_cast<wope::i32>(c.b) * 95) / 100 + 4), 255U};
    }

    // Rain: darker soaked surfaces + glossy wet puddles on inner asphalt (never over edge lines).
    if (surface == f1_racer::SurfaceType::Asphalt) {
        if (allow_puddles) {
            constexpr wope::u32 kPuddleCell = 14U;
            const wope::u32 px = x / kPuddleCell;
            const wope::u32 py = y / kPuddleCell;
            const wope::u32 ph = wope::hash_2d(px + 131U, py + 977U);
            const wope::i32 lx = static_cast<wope::i32>(x % kPuddleCell) - 7;
            const wope::i32 ly = static_cast<wope::i32>(y % kPuddleCell) - 7;
            if (((ph & 15U) == 0U) && (lx * lx + ly * ly <= 22)) {
                const bool glint = ((x + y) & 3U) == 0U && (h & 3U) == 0U;
                return glint ? wope::Color{122U, 152U, 182U, 255U}
                             : wope::Color{42U, 56U, 72U, 255U};
            }
        }
        return {clamp_u8((static_cast<wope::i32>(c.r) * 68) / 100),
                clamp_u8((static_cast<wope::i32>(c.g) * 74) / 100),
                clamp_u8((static_cast<wope::i32>(c.b) * 86) / 100 + 6), 255U};
    }

    return {clamp_u8((static_cast<wope::i32>(c.r) * 72) / 100),
            clamp_u8((static_cast<wope::i32>(c.g) * 78) / 100),
            clamp_u8((static_cast<wope::i32>(c.b) * 88) / 100 + 4), 255U};
}

void stamp_sim_line_on_ground(wope::PixelBuffer& buf, wope::Vec2 a_sim, wope::Vec2 b_sim,
                              wope::Color col, wope::i32 thickness = 1) noexcept {
    buf.draw_line(a_sim, b_sim, col, thickness);
}

[[nodiscard]] wope::f32 overpass_shadow_factor_at(const f1_racer::TrackData& track,
                                                  wope::Vec2 sim_pos) noexcept {
    if (!track.has_overpass || track.overpass_grid.empty() || track.samples.empty()) {
        return 1.0F;
    }
    const wope::u32 px = static_cast<wope::u32>(
        std::clamp(sim_pos.x, 0.0F, static_cast<wope::f32>(f1_racer::kTrackWidth - 1U)));
    const wope::u32 py = static_cast<wope::u32>(
        std::clamp(sim_pos.y, 0.0F, static_cast<wope::f32>(f1_racer::kTrackHeight - 1U)));
    const wope::u32 spx = std::min<wope::u32>(f1_racer::kTrackWidth - 1U, px + 6U);
    const wope::u32 spy = std::min<wope::u32>(f1_racer::kTrackHeight - 1U, py + 6U);
    const wope::u32 ogx = spx / f1_racer::kGridCellSize;
    const wope::u32 ogy = spy / f1_racer::kGridCellSize;
    const auto& ocell =
        track.overpass_grid[static_cast<wope::usize>(ogy) * f1_racer::kGridWidth + ogx];
    if ((ocell.flags & f1_racer::kTrackCellOverpass) == 0U ||
        ocell.nearest_sample >= track.samples.size()) {
        return 1.0F;
    }
    const auto& osmp = track.samples[ocell.nearest_sample];
    if (osmp.elevation < 0.35F) {
        return 1.0F;
    }
    const wope::f32 sx = sim_pos.x + osmp.elevation * 6.0F;
    const wope::f32 sy = sim_pos.y + osmp.elevation * 6.0F;
    const wope::Vec2 od{sx - osmp.pos.x, sy - osmp.pos.y};
    const wope::f32 o_lat = std::abs(wope::dot(od, osmp.normal));
    const wope::f32 o_lon = std::abs(wope::dot(od, osmp.tangent));
    const wope::f32 shadow_hw = track.corridor_half_width + 7.5F;
    if (o_lat > shadow_hw || o_lon > 24.0F) {
        return 1.0F;
    }
    const wope::f32 edge_fade = std::clamp((shadow_hw - o_lat) / 7.0F, 0.0F, 1.0F);
    const wope::f32 strength = (track.palette.theme == f1_racer::TrackTheme::Clouds) ? 0.30F : 0.44F;
    return 1.0F - strength * osmp.elevation * edge_fade;
}

void build_track_kerbs_and_barriers_3d(const f1_racer::TrackData& track,
                                       f1_racer::WeatherType weather, CircuitScene3D& out) {
    if (track.samples.size() < 4U) {
        return;
    }

    const wope::usize n = track.samples.size();
    const f1_racer::TrackTheme theme = track.palette.theme;
    const bool is_galaxy = (theme == f1_racer::TrackTheme::Galaxy);
    const bool is_volcano = (theme == f1_racer::TrackTheme::Volcano);

    auto tint_deck = [&](wope::Color c, f1_racer::SurfaceType surf) noexcept {
        return tint_ground_for_weather(c, weather, surf, track.palette.is_ice_track, 0U, 0U, 0U,
                                       theme, false);
    };

    // Use 1-sample resolution on multi-layer circuits so ground segments meet ramp feet seamlessly.
    const wope::usize step = track.has_overpass ? 1U : 2U;
    for (wope::usize i = 0U; i < n; i += step) {
        const auto& s0 = track.samples[i];
        const auto& s1 = track.samples[(i + step) % n];
        if (s0.elevation > 0.001F || s1.elevation > 0.001F) {
            continue;
        }
        const bool stripe_even = ((i / 2U) & 1U) == 0U;

        const wope::Vec2 p0_w{s0.pos.x * kWorldScale, s0.pos.y * kWorldScale};
        const wope::Vec2 p1_w{s1.pos.x * kWorldScale, s1.pos.y * kWorldScale};
        const wope::Vec2 n0 = s0.normal;
        const wope::Vec2 n1 = s1.normal;

        const wope::f32 road_hw0 = s0.half_width * kWorldScale;
        const wope::f32 road_hw1 = s1.half_width * kWorldScale;
        const wope::f32 kerb_w = std::max(0.32F, track.kerb_width * kWorldScale);
        const wope::f32 corr_hw = track.corridor_half_width * kWorldScale;

        // 1. Raised 3D ocean bridges on Layer 0 (full corridor width matching island barriers & overpass ramps).
        if (s0.is_bridge || s1.is_bridge) {
            const wope::f32 groove_hw0 = road_hw0 * 0.34F;
            const wope::f32 groove_hw1 = road_hw1 * 0.34F;
            const wope::f32 line_in0 = std::max(groove_hw0 + 0.20F, road_hw0 - 0.24F);
            const wope::f32 line_in1 = std::max(groove_hw1 + 0.20F, road_hw1 - 0.24F);
            const wope::Vec2 mid_sim = (s0.pos + s1.pos) * 0.5F;
            const wope::f32 ov_shadow = overpass_shadow_factor_at(track, mid_sim);

            const wope::Color deck_col = shade_color(
                tint_deck(stripe_even ? track.palette.asphalt_a
                                      : shade_color(track.palette.asphalt_a, 0.95F),
                          f1_racer::SurfaceType::Asphalt),
                ov_shadow);
            const wope::Color groove_col = shade_color(
                tint_deck(track.palette.groove, f1_racer::SurfaceType::Asphalt), ov_shadow);
            const wope::Color line_col = shade_color(
                tint_deck(track.palette.line_white, f1_racer::SurfaceType::Asphalt), ov_shadow);
            const wope::Color bridge_sh = shade_color(
                tint_deck(stripe_even ? wope::Color{146U, 148U, 144U, 255U}
                                      : wope::Color{136U, 138U, 134U, 255U},
                          f1_racer::SurfaceType::Gravel),
                ov_shadow);

            // Non-overlapping asphalt lanes, white edge lines, and shoulders across [-corr_hw, +corr_hw].
            append_sloped_ribbon_quad(out.bridge_deck_mesh, p0_w - n0 * groove_hw0,
                                      p0_w + n0 * groove_hw0, p1_w - n1 * groove_hw1,
                                      p1_w + n1 * groove_hw1, kBridgeDeckY, kBridgeDeckY,
                                      groove_col);
            append_sloped_ribbon_quad(out.bridge_deck_mesh, p0_w - n0 * line_in0,
                                      p0_w - n0 * groove_hw0, p1_w - n1 * line_in1,
                                      p1_w - n1 * groove_hw1, kBridgeDeckY, kBridgeDeckY, deck_col);
            append_sloped_ribbon_quad(out.bridge_deck_mesh, p0_w + n0 * groove_hw0,
                                      p0_w + n0 * line_in0, p1_w + n1 * groove_hw1,
                                      p1_w + n1 * line_in1, kBridgeDeckY, kBridgeDeckY, deck_col);
            append_sloped_ribbon_quad(out.bridge_deck_mesh, p0_w - n0 * road_hw0,
                                      p0_w - n0 * line_in0, p1_w - n1 * road_hw1,
                                      p1_w - n1 * line_in1, kBridgeDeckY, kBridgeDeckY, line_col);
            append_sloped_ribbon_quad(out.bridge_deck_mesh, p0_w + n0 * line_in0,
                                      p0_w + n0 * road_hw0, p1_w + n1 * line_in1,
                                      p1_w + n1 * road_hw1, kBridgeDeckY, kBridgeDeckY, line_col);
            if (corr_hw > road_hw0 + 0.05F) {
                append_sloped_ribbon_quad(out.bridge_deck_mesh, p0_w - n0 * corr_hw,
                                          p0_w - n0 * road_hw0, p1_w - n1 * corr_hw,
                                          p1_w - n1 * road_hw1, kBridgeDeckY, kBridgeDeckY,
                                          bridge_sh);
                append_sloped_ribbon_quad(out.bridge_deck_mesh, p0_w + n0 * road_hw0,
                                          p0_w + n0 * corr_hw, p1_w + n1 * road_hw1,
                                          p1_w + n1 * corr_hw, kBridgeDeckY, kBridgeDeckY,
                                          bridge_sh);
            }

            // Dashed center lane stripe on bridge deck.
            if (stripe_even) {
                const wope::Vec2 m0L = p0_w - n0 * 0.14F;
                const wope::Vec2 m0R = p0_w + n0 * 0.14F;
                const wope::Vec2 m1L = p1_w - n1 * 0.14F;
                const wope::Vec2 m1R = p1_w + n1 * 0.14F;
                append_sloped_ribbon_quad(out.bridge_deck_mesh, m0L, m0R, m1L, m1R,
                                          kBridgeDeckY + 0.015F, kBridgeDeckY + 0.015F, line_col);
            }

            // Seamlessly mitred side bridge parapets & steel girder skirts reaching into water.
            const wope::Color rail_top = shade_color(
                stripe_even ? wope::Color{236U, 240U, 246U, 255U}
                            : wope::Color{206U, 52U, 46U, 255U},
                ov_shadow);
            const wope::Color rail_side = shade_color({255U, 255U, 255U, 255U}, ov_shadow);
            append_sloped_wall_strip_xz(
                out.bridges_mesh, p0_w - n0 * (corr_hw + 0.53F), p0_w - n0 * (corr_hw - 0.03F),
                p1_w - n1 * (corr_hw + 0.53F), p1_w - n1 * (corr_hw - 0.03F), -0.05F,
                kBridgeDeckY + 0.56F, -0.05F, kBridgeDeckY + 0.56F, rail_side, rail_top, false,
                false, false, 0.45F);
            append_sloped_wall_strip_xz(
                out.bridges_mesh, p0_w + n0 * (corr_hw - 0.03F), p0_w + n0 * (corr_hw + 0.53F),
                p1_w + n1 * (corr_hw - 0.03F), p1_w + n1 * (corr_hw + 0.53F), -0.05F,
                kBridgeDeckY + 0.56F, -0.05F, kBridgeDeckY + 0.56F, rail_side, rail_top, false,
                false, false, 0.45F);
            continue;
        }

        // 2. Raised 3D alternating kerbs on medium/tight corners.
        const wope::f32 curv = std::max(std::abs(s0.curvature), std::abs(s1.curvature));
        if (curv > 0.0032F) {
            const wope::Color kcol = stripe_even ? track.palette.kerb_a : track.palette.kerb_b;
            const wope::Color kside = shade_color(kcol, 0.78F);
            for (wope::f32 side : {-1.0F, 1.0F}) {
                const wope::Vec2 ka = p0_w + n0 * (side * (road_hw0 + kerb_w * 0.42F));
                const wope::Vec2 kb = p1_w + n1 * (side * (road_hw1 + kerb_w * 0.42F));
                append_oriented_wall_xz(out.kerbs_mesh, ka, kb, kerb_w * 0.48F, 0.0F, 0.13F,
                                        kside, kcol, false);
            }
        }

        // 3. Raised 3D safety barriers / tire walls / neon energy rails along corridor boundary.
        for (wope::f32 side : {-1.0F, 1.0F}) {
            const wope::Vec2 sim_a = s0.pos + s0.normal * (side * track.corridor_half_width);
            const wope::Vec2 sim_b = s1.pos + s1.normal * (side * track.corridor_half_width);
            const wope::Vec2 sim_mid = (sim_a + sim_b) * 0.5F;

            // Verify this barrier segment sits on the true outer corridor boundary (never crosses another lane).
            if (track.sample_barrier(sim_mid, s0.layer).signed_distance > 2.4F) {
                continue;
            }
            const wope::Vec2 ba = p0_w + n0 * (side * (corr_hw + 0.25F));
            const wope::Vec2 bb = p1_w + n1 * (side * (corr_hw + 0.25F));

            wope::Color b_top = stripe_even ? track.palette.barrier_a : track.palette.barrier_b;
            wope::Color b_side = is_galaxy ? b_top
                                           : (is_volcano ? shade_color(b_top, 0.85F)
                                                         : wope::Color{255U, 255U, 255U, 255U});
            const wope::f32 b_height = is_galaxy ? 0.52F : 0.66F;
            append_oriented_wall_xz(out.barriers_mesh, ba, bb, 0.28F, 0.0F, b_height, b_side,
                                    b_top, false, 0.40F);
        }
    }
}

void build_overpass_decks_and_ramps_3d(const f1_racer::TrackData& track,
                                       f1_racer::WeatherType weather, CircuitScene3D& out) {
    if (!track.has_overpass || track.samples.size() < 4U) {
        return;
    }

    const wope::usize n = track.samples.size();
    const auto& pal = track.palette;
    const f1_racer::TrackTheme theme = pal.theme;
    const bool is_clouds = (theme == f1_racer::TrackTheme::Clouds);
    const bool is_islands = (theme == f1_racer::TrackTheme::Islands);
    const bool is_galaxy = (theme == f1_racer::TrackTheme::Galaxy);

    auto tint_deck = [&](wope::Color c, f1_racer::SurfaceType surf) noexcept {
        return tint_ground_for_weather(c, weather, surf, pal.is_ice_track, 0U, 0U, 0U, theme,
                                       false);
    };

    // Theme-tailored viaduct deck, soffit, guardrail, and support pier palette (weather-tinted).
    const wope::Color shoulder_a = tint_deck(
        is_clouds ? wope::Color{230U, 236U, 248U, 255U}
                  : (is_islands ? wope::Color{148U, 150U, 144U, 255U}
                                : (is_galaxy ? wope::Color{56U, 46U, 96U, 255U}
                                             : wope::Color{116U, 120U, 126U, 255U})),
        f1_racer::SurfaceType::Gravel);
    const wope::Color shoulder_b = shade_color(shoulder_a, 0.94F);
    const wope::Color soffit_col =
        is_clouds ? wope::Color{142U, 162U, 198U, 255U}
                  : (is_islands ? wope::Color{52U, 68U, 84U, 255U}
                                : (is_galaxy ? wope::Color{28U, 24U, 54U, 255U}
                                             : wope::Color{54U, 60U, 68U, 255U}));
    const wope::Color girder_col = shade_color(soffit_col, 0.80F);
    const wope::Color pier_col =
        is_clouds ? wope::Color{236U, 242U, 252U, 255U}
                  : (is_islands ? wope::Color{172U, 176U, 180U, 255U}
                                : (is_galaxy ? wope::Color{62U, 56U, 108U, 255U}
                                             : wope::Color{156U, 160U, 168U, 255U}));
    const wope::Color plinth_col =
        is_clouds ? wope::Color{248U, 206U, 72U, 255U} : shade_color(pier_col, 0.68F);
    const wope::Color capital_col =
        is_clouds ? wope::Color{250U, 208U, 68U, 255U} : shade_color(pier_col, 0.84F);

    const wope::f32 corr_hw = track.corridor_half_width * kWorldScale;
    const wope::f32 kerb_w = std::max(0.32F, track.kerb_width * kWorldScale);
    const wope::f32 underpass_clear = track.corridor_half_width + 10.0F;
    const wope::f32 underpass_clear_sq = underpass_clear * underpass_clear;

    wope::u32 span_idx = 0U;
    for (wope::usize i = 0U; i < n; ++i) {
        const auto& s0 = track.samples[i];
        const auto& s1 = track.samples[(i + 1U) % n];
        if (s0.elevation <= 0.001F && s1.elevation <= 0.001F) {
            continue;
        }

        const bool stripe_even = ((i / 2U) & 1U) == 0U;
        const bool is_joint = (span_idx % 8U) == 0U && s0.elevation > 0.30F;
        const wope::Vec2 p0_w{s0.pos.x * kWorldScale, s0.pos.y * kWorldScale};
        const wope::Vec2 p1_w{s1.pos.x * kWorldScale, s1.pos.y * kWorldScale};
        const wope::Vec2 n0 = s0.normal;
        const wope::Vec2 n1 = s1.normal;

        // Only lift ground-level ramp feet slightly (+0.012F) to avoid Z-fighting with y=0 ground;
        // elevated deck and ocean-bridge joints sit at exact sample_deck_y().
        const wope::f32 y0 =
            sample_deck_y(s0) + ((s0.elevation <= 0.001F && !s0.is_bridge) ? 0.012F : 0.0F);
        const wope::f32 y1 =
            sample_deck_y(s1) + ((s1.elevation <= 0.001F && !s1.is_bridge) ? 0.012F : 0.0F);
        const wope::f32 y0_under = std::max(0.0F, y0 - kOverpassDeckThickness);
        const wope::f32 y1_under = std::max(0.0F, y1 - kOverpassDeckThickness);

        const wope::f32 road_hw0 = s0.half_width * kWorldScale;
        const wope::f32 road_hw1 = s1.half_width * kWorldScale;
        const wope::f32 groove_hw0 = road_hw0 * 0.34F;
        const wope::f32 groove_hw1 = road_hw1 * 0.34F;
        const wope::f32 line_in0 = std::max(groove_hw0 + 0.20F, road_hw0 - 0.25F);
        const wope::f32 line_in1 = std::max(groove_hw1 + 0.20F, road_hw1 - 0.25F);
        const wope::f32 kerb_out0 = std::min(corr_hw, road_hw0 + kerb_w);
        const wope::f32 kerb_out1 = std::min(corr_hw, road_hw1 + kerb_w);

        const wope::Color asphalt_col = tint_deck(
            is_joint ? shade_color(pal.asphalt_a, 0.88F)
                     : (stripe_even ? pal.asphalt_a : shade_color(pal.asphalt_a, 0.96F)),
            f1_racer::SurfaceType::Asphalt);
        const wope::Color groove_col = tint_deck(
            is_joint ? shade_color(pal.groove, 0.88F) : pal.groove, f1_racer::SurfaceType::Asphalt);
        const wope::Color line_col = tint_deck(pal.line_white, f1_racer::SurfaceType::Asphalt);
        const wope::Color kerb_col =
            tint_deck(stripe_even ? pal.kerb_a : pal.kerb_b, f1_racer::SurfaceType::Kerb);
        const wope::Color sh_col = stripe_even ? shoulder_a : shoulder_b;

        // 1. Non-overlapping sloped/elevated road deck strips across [-corr_hw, +corr_hw].
        // Center racing groove.
        append_sloped_ribbon_quad(out.overpass_mesh, p0_w - n0 * groove_hw0, p0_w + n0 * groove_hw0,
                                  p1_w - n1 * groove_hw1, p1_w + n1 * groove_hw1, y0, y1,
                                  groove_col);

        // Left & right asphalt lanes.
        append_sloped_ribbon_quad(out.overpass_mesh, p0_w - n0 * line_in0, p0_w - n0 * groove_hw0,
                                  p1_w - n1 * line_in1, p1_w - n1 * groove_hw1, y0, y1,
                                  asphalt_col);
        append_sloped_ribbon_quad(out.overpass_mesh, p0_w + n0 * groove_hw0, p0_w + n0 * line_in0,
                                  p1_w + n1 * groove_hw1, p1_w + n1 * line_in1, y0, y1,
                                  asphalt_col);

        // Crisp white/gold road edge lines.
        append_sloped_ribbon_quad(out.overpass_mesh, p0_w - n0 * road_hw0, p0_w - n0 * line_in0,
                                  p1_w - n1 * road_hw1, p1_w - n1 * line_in1, y0, y1, line_col);
        append_sloped_ribbon_quad(out.overpass_mesh, p0_w + n0 * line_in0, p0_w + n0 * road_hw0,
                                  p1_w + n1 * line_in1, p1_w + n1 * road_hw1, y0, y1, line_col);

        // Kerb & viaduct shoulder strips out to the physics corridor edge.
        append_sloped_ribbon_quad(out.overpass_mesh, p0_w - n0 * kerb_out0, p0_w - n0 * road_hw0,
                                  p1_w - n1 * kerb_out1, p1_w - n1 * road_hw1, y0, y1, kerb_col);
        append_sloped_ribbon_quad(out.overpass_mesh, p0_w + n0 * road_hw0, p0_w + n0 * kerb_out0,
                                  p1_w + n1 * road_hw1, p1_w + n1 * kerb_out1, y0, y1, kerb_col);

        if (corr_hw > kerb_out0 + 0.05F) {
            append_sloped_ribbon_quad(out.overpass_mesh, p0_w - n0 * corr_hw,
                                      p0_w - n0 * kerb_out0, p1_w - n1 * corr_hw,
                                      p1_w - n1 * kerb_out1, y0, y1, sh_col);
            append_sloped_ribbon_quad(out.overpass_mesh, p0_w + n0 * kerb_out0,
                                      p0_w + n0 * corr_hw, p1_w + n1 * kerb_out1,
                                      p1_w + n1 * corr_hw, y0, y1, sh_col);
        }

        // 2. Solid bridge deck underside soffit & structural cross-girders.
        if (y0_under > 0.04F || y1_under > 0.04F) {
            append_sloped_ribbon_quad(out.overpass_mesh, p0_w - n0 * corr_hw, p0_w + n0 * corr_hw,
                                      p1_w - n1 * corr_hw, p1_w + n1 * corr_hw, y0_under, y1_under,
                                      soffit_col, true);
            if ((span_idx % 4U) == 0U && y0_under > 0.35F) {
                const wope::Vec2 ga = p0_w - n0 * (corr_hw + 0.12F);
                const wope::Vec2 gb = p0_w + n0 * (corr_hw + 0.12F);
                append_oriented_wall_xz(out.overpass_mesh, ga, gb, 0.16F,
                                        std::max(0.0F, y0_under - 0.22F), y0_under + 0.02F,
                                        girder_col, girder_col, true);
            }
        }

        // 3. Seamless mitred sloped side viaduct parapets aligned flush with ground barriers [corr_hw-0.03, corr_hw+0.53].
        const bool cap_start = (s0.elevation <= 0.001F);
        const bool cap_end = (s1.elevation <= 0.001F);
        const wope::Color rail_top = stripe_even ? pal.barrier_a : pal.barrier_b;
        const wope::Color rail_side =
            is_clouds ? wope::Color{236U, 242U, 252U, 255U}
                      : (is_galaxy ? rail_top : wope::Color{255U, 255U, 255U, 255U});

        // Left wall (-n side): outer edge at -(corr_hw + 0.53), inner edge at -(corr_hw - 0.03).
        append_sloped_wall_strip_xz(
            out.overpass_rails_mesh, p0_w - n0 * (corr_hw + 0.53F), p0_w - n0 * (corr_hw - 0.03F),
            p1_w - n1 * (corr_hw + 0.53F), p1_w - n1 * (corr_hw - 0.03F), y0_under, y0 + 0.645F,
            y1_under, y1 + 0.645F, rail_side, rail_top, cap_start, cap_end, true, 0.45F);

        // Right wall (+n side): inner edge at +(corr_hw - 0.03), outer edge at +(corr_hw + 0.53).
        append_sloped_wall_strip_xz(
            out.overpass_rails_mesh, p0_w + n0 * (corr_hw - 0.03F), p0_w + n0 * (corr_hw + 0.53F),
            p1_w + n1 * (corr_hw - 0.03F), p1_w + n1 * (corr_hw + 0.53F), y0_under, y0 + 0.645F,
            y1_under, y1 + 0.645F, rail_side, rail_top, cap_start, cap_end, true, 0.45F);

        // 4. Sturdy vertical 3D support piers tucked under the elevated deck (kept clear of underpass!).
        if ((span_idx % 5U) == 2U && s0.elevation >= 0.55F) {
            const wope::f32 pier_top = y0_under + 0.06F;
            const wope::f32 pier_bot = is_islands ? -0.10F : 0.0F;
            if (pier_top - pier_bot > 0.55F) {
                const wope::f32 pier_off_sim = track.corridor_half_width - 4.0F;
                for (wope::f32 side : {-1.0F, 1.0F}) {
                    const wope::Vec2 sim_p = s0.pos + s0.normal * (side * pier_off_sim);
                    if (sim_p.x < 12.0F ||
                        sim_p.x > static_cast<wope::f32>(f1_racer::kTrackWidth) - 12.0F ||
                        sim_p.y < 12.0F ||
                        sim_p.y > static_cast<wope::f32>(f1_racer::kTrackHeight) - 12.0F) {
                        continue;
                    }
                    bool hits_underpass = false;
                    for (const auto& os : track.samples) {
                        if (os.layer == f1_racer::kTrackLayerGround &&
                            wope::distance_sq(sim_p, os.pos) < underpass_clear_sq) {
                            hits_underpass = true;
                            break;
                        }
                    }
                    if (hits_underpass) {
                        continue;
                    }

                    const wope::f32 wx = sim_p.x * kWorldScale;
                    const wope::f32 wz = sim_p.y * kWorldScale;
                    const wope::f32 plinth_h = 0.26F;
                    const wope::f32 cap_h = 0.22F;
                    const wope::f32 shaft_bot = pier_bot + plinth_h;
                    const wope::f32 shaft_top = std::max(shaft_bot + 0.10F, pier_top - cap_h);
                    const wope::f32 shaft_h = shaft_top - shaft_bot;

                    out.overpass_mesh.append_box(
                        {wx, pier_bot + plinth_h * 0.5F, wz}, {0.50F, plinth_h * 0.5F, 0.50F},
                        plinth_col, wope::box_face::kTopAndSides);
                    out.overpass_mesh.append_box(
                        {wx, shaft_bot + shaft_h * 0.5F, wz}, {0.34F, shaft_h * 0.5F, 0.34F},
                        pier_col, wope::box_face::kTopAndSides);
                    out.overpass_mesh.append_box(
                        {wx, shaft_top + cap_h * 0.5F, wz}, {0.48F, cap_h * 0.5F, 0.48F},
                        capital_col, wope::box_face::kTopAndSides);
                }
            }
        }

        ++span_idx;
    }
}

void build_start_gantry_3d(const f1_racer::TrackData& track, CircuitScene3D& out) {
    if (track.samples.empty()) {
        return;
    }

    const f1_racer::SplineSample s0 = track.sample_at_distance(0.0F);
    const wope::Vec2 center_w{s0.pos.x * kWorldScale, s0.pos.y * kWorldScale};
    const wope::Vec2 n = s0.normal;
    const wope::Vec2 t = s0.tangent;
    const wope::f32 span_half = (track.road_half_width + 9.0F) * kWorldScale;

    const wope::Vec2 pillar_l = center_w - n * span_half;
    const wope::Vec2 pillar_r = center_w + n * span_half;

    const bool is_galaxy = (track.palette.theme == f1_racer::TrackTheme::Galaxy);
    const wope::Color steel = is_galaxy ? wope::Color{44U, 48U, 82U, 255U}
                                        : wope::Color{174U, 182U, 194U, 255U};
    const wope::Color accent = is_galaxy ? wope::Color{68U, 236U, 255U, 255U} : kF1Red;
    const wope::Color housing{20U, 24U, 32U, 255U};

    // Twin steel support towers on either side of the track.
    for (const wope::Vec2& p : {pillar_l, pillar_r}) {
        out.gantry_mesh.append_box({p.x, 2.25F, p.y}, {0.36F, 2.25F, 0.36F}, steel,
                                   wope::box_face::kTopAndSides);
        out.gantry_mesh.append_box({p.x, 0.32F, p.y}, {0.52F, 0.32F, 0.52F}, accent,
                                   wope::box_face::kTopAndSides);
    }

    // Overhead bridge gantry beam spanning across the track at y = 3.80..4.58.
    append_oriented_wall_xz(out.gantry_mesh, pillar_l, pillar_r, 0.42F, 3.80F, 4.58F, steel,
                            accent, true);

    // Dark F1 starting-light housing mounted proudly along the top/front edge so all 5 LEDs read clearly from top-down!
    const wope::Vec2 pod_l = center_w - n * (span_half * 0.62F) - t * 0.14F;
    const wope::Vec2 pod_r = center_w + n * (span_half * 0.62F) - t * 0.14F;
    append_oriented_wall_xz(out.gantry_mesh, pod_l, pod_r, 0.36F, 4.56F, 4.86F, housing, housing,
                            true);

    // Store world positions of the 5 countdown LED light pods atop the gantry housing.
    out.gantry_yaw = sim_heading_to_yaw(std::atan2(t.y, t.x));
    for (wope::usize i = 0U; i < 5U; ++i) {
        const wope::f32 frac = (static_cast<wope::f32>(i) - 2.0F) * 0.25F;
        const wope::Vec2 lp = center_w + n * (span_half * frac) - t * 0.18F;
        out.gantry_lights[i] = {lp.x, 4.84F, lp.y};
    }
}

void build_goal_fences_3d(const f1_racer::TrackData& track, CircuitScene3D& out) {
    const wope::Color post_col{184U, 190U, 198U, 255U};
    const wope::Color rail_col{224U, 228U, 234U, 255U};
    for (const auto& seg : track.goal_fences) {
        const wope::Vec2 a{seg.start.x * kWorldScale, seg.start.y * kWorldScale};
        const wope::Vec2 b{seg.end.x * kWorldScale, seg.end.y * kWorldScale};
        append_oriented_wall_xz(out.fences_mesh, a, b, 0.05F, 0.45F, 0.56F, rail_col, rail_col,
                                true);
        append_oriented_wall_xz(out.fences_mesh, a, b, 0.04F, 0.20F, 0.28F, post_col, post_col,
                                false);
        const wope::f32 len = wope::length(b - a);
        const wope::u32 posts = std::max<wope::u32>(2U, static_cast<wope::u32>(len / 1.4F) + 1U);
        for (wope::u32 pi = 0U; pi < posts; ++pi) {
            const wope::f32 u =
                posts > 1U ? static_cast<wope::f32>(pi) / static_cast<wope::f32>(posts - 1U) : 0.0F;
            const wope::Vec2 p = a + (b - a) * u;
            out.fences_mesh.append_box({p.x, 0.30F, p.y}, {0.06F, 0.30F, 0.06F}, post_col,
                                       wope::box_face::kTopAndSides);
        }
    }
}

void build_prop_instances_3d(const f1_racer::TrackData& track, CircuitScene3D& out) {
    out.props.reserve(track.props.size());
    for (const auto& prop : track.props) {
        PropInstance3D inst{};
        inst.world_pos = sim_to_world_pos(prop.pos, 0.0F);
        inst.half_extents_xz = {
            std::max(0.45F, prop.size.x * 0.5F * kWorldScale),
            std::max(0.45F, prop.size.y * 0.5F * kWorldScale),
        };
        inst.kind = prop.kind;
        inst.variant = prop.variant;
        inst.cull_radius = std::max(inst.half_extents_xz.x, inst.half_extents_xz.y) + 3.5F;

        // Orient grandstands and pit garages parallel to the nearest spline segment facing the track!
        if ((prop.kind == f1_racer::kPropGrandstand || prop.kind == f1_racer::kPropPitGarage) &&
            !track.samples.empty()) {
            const auto tq = track.sample_at(prop.pos);
            wope::f32 tangent_ang = std::atan2(tq.tangent.y, tq.tangent.x);
            if (tq.signed_offset < 0.0F) {
                tangent_ang += kPi;
            }
            inst.yaw = sim_heading_to_yaw(tangent_ang);
        } else {
            const wope::u32 h = wope::hash_2d(static_cast<wope::u32>(std::abs(prop.pos.x)),
                                              static_cast<wope::u32>(std::abs(prop.pos.y)));
            inst.yaw = (prop.kind == f1_racer::kPropBuilding &&
                        track.palette.theme == f1_racer::TrackTheme::City)
                           ? 0.0F
                           : (static_cast<wope::f32>(h & 15U) * (kTwoPi / 16.0F));
        }

        out.props.push_back(inst);
    }
}

}  // namespace

F1AssetLibrary3D build_f1_asset_library_3d() {
    F1AssetLibrary3D lib{};
    lib.textures = build_shared_textures();

    const auto& roster = f1_racer::get_driver_roster();
    for (wope::usize i = 0U; i < f1_racer::kCarCount; ++i) {
        lib.cars[i] = build_f1_car_mesh(roster[i]);
    }

    build_grandstand_meshes(lib.grandstand_structure, lib.grandstand_tiers);
    build_pit_garage_meshes(lib.pit_garage_walls, lib.pit_garage_roof);
    lib.bridge_pylon = build_bridge_pylon_mesh();

    lib.tree_oak = build_oak_tree_mesh();
    lib.tree_pine = build_pine_tree_mesh(false);
    lib.tree_snow_pine = build_pine_tree_mesh(true);
    lib.tree_palm = build_palm_tree_mesh();
    lib.tree_cactus = build_cactus_mesh();

    lib.city_tower_shaft = build_city_tower_shaft_mesh();
    lib.city_tower_roof_helipad = build_city_tower_roof_mesh(true);
    lib.city_tower_roof_penthouse = build_city_tower_roof_mesh(false);
    lib.village_cottage = build_village_cottage_mesh();
    lib.beach_hut = build_beach_hut_mesh();
    lib.desert_mesa = build_desert_mesa_mesh();
    lib.mountain_peak = build_mountain_peak_mesh();
    lib.volcano_spire = build_volcano_spire_mesh();
    lib.cloud_puff = build_cloud_puff_mesh();
    lib.planet_body = build_planet_body_mesh();
    lib.planet_ring = build_planet_ring_mesh();

    lib.park_fountain = build_park_fountain_mesh();
    lib.park_fountain_spray = build_park_fountain_spray_mesh();
    lib.park_flowerbed = build_park_flowerbed_mesh();
    lib.beach_umbrella = build_beach_umbrella_mesh();
    lib.windmill_tower = build_windmill_tower_mesh();
    lib.windmill_sails = build_windmill_sails_mesh();
    lib.lighthouse = build_lighthouse_mesh();
    lib.lighthouse_lamp = build_lighthouse_lamp_mesh();
    lib.lighthouse_beam = build_lighthouse_beam_mesh();
    lib.volcano_vent = build_volcano_vent_mesh();
    lib.volcano_vent_lava = build_volcano_vent_lava_mesh();
    lib.cloud_temple = build_cloud_temple_mesh();
    lib.asteroid = build_asteroid_mesh();
    lib.igloo = build_igloo_mesh();
    lib.alpine_chalet = build_alpine_chalet_mesh();
    lib.boulder = build_boulder_mesh();

    build_destructible_meshes(lib);
    build_living_and_fx_meshes(lib);

    return lib;
}

wope::Texture3D build_circuit_ground_texture_3d(const f1_racer::TrackData& track,
                                                f1_racer::WeatherType weather) {
    // Crisp 1024 x 768 ground texture (1:1 simulation pixels) for razor-sharp roads, edge lines,
    // checkered finish band, starting grid boxes, and biome ground detail under 3D meshes!
    constexpr wope::u32 kW = f1_racer::kTrackWidth;
    constexpr wope::u32 kH = f1_racer::kTrackHeight;
    wope::PixelBuffer buf{kW, kH};

    const auto& pal = track.palette;
    const f1_racer::TrackTheme theme = pal.theme;
    const bool has_land_zones = !track.land_zones.empty();
    const bool has_feature_zones = !track.feature_zones.empty();
    const wope::usize sample_count = track.samples.size();

    for (wope::u32 py = 0U; py < kH; ++py) {
        const wope::f32 wy = static_cast<wope::f32>(py) + 0.5F;
        const wope::u32 gy = py / f1_racer::kGridCellSize;
        for (wope::u32 px = 0U; px < kW; ++px) {
            const wope::f32 wx = static_cast<wope::f32>(px) + 0.5F;
            const wope::u32 gx = px / f1_racer::kGridCellSize;
            const auto& cell = track.grid[static_cast<wope::usize>(gy) * f1_racer::kGridWidth + gx];
            const wope::u32 h = wope::hash_2d(px, py);
            const bool is_bridge = (cell.flags & f1_racer::kTrackCellBridge) != 0U;

            // Decode signed lateral distance accurately (cell.signed_offset_q is quantized by 16.0F)
            // and refine with exact dot product against nearest spline sample for smooth 1px road edges!
            wope::f32 signed_off = static_cast<wope::f32>(cell.signed_offset_q) / 16.0F;
            wope::f32 road_hw = track.road_half_width;
            if (sample_count > 0U && cell.nearest_sample < sample_count &&
                std::abs(signed_off) < track.corridor_half_width + 12.0F) {
                const auto& smp = track.samples[cell.nearest_sample];
                road_hw = smp.half_width;
                const wope::Vec2 d{wx - smp.pos.x, wy - smp.pos.y};
                signed_off = wope::dot(d, smp.normal);
            }
            const wope::f32 off_abs = std::abs(signed_off);

            wope::Color col = pal.turf_a;

            if (is_bridge) {
                // Turquoise ocean beneath elevated 3D bridge deck.
                const bool ripple = ((px + py * 2U) & 15U) == 0U && (h & 3U) == 0U;
                col = ripple ? wope::Color{98U, 202U, 228U, 255U}
                             : (((px / 10U + py / 10U) & 1U) == 0U ? pal.water_a : pal.water_b);
            } else if (off_abs <= road_hw) {
                // True road surface: dark racing asphalt (or Arctic blue ice) + crisp 2px white edge line!
                if (off_abs >= road_hw - 2.0F) {
                    col = pal.line_white;
                } else {
                    const bool speckle = (h & 3U) == 0U;
                    col = speckle ? pal.asphalt_b : pal.asphalt_a;
                    // Subtle rubbered-in racing groove down the center.
                    if (off_abs < road_hw * 0.38F && ((h & 3U) != 0U)) {
                        col = pal.groove;
                    }
                    if (pal.is_ice_track && ((px + py) & 15U) == 0U) {
                        col = {228U, 244U, 255U, 255U};
                    }
                    if (theme == f1_racer::TrackTheme::Galaxy && off_abs < 2.2F &&
                        ((cell.nearest_sample / 2U) & 1U) == 0U) {
                        col = {94U, 226U, 255U, 255U};
                    }
                }
            } else if (cell.surface == f1_racer::SurfaceType::Kerb) {
                const bool alt = ((cell.nearest_sample / 2U) & 1U) == 0U;
                col = alt ? pal.kerb_a : pal.kerb_b;
            } else if (cell.surface == f1_racer::SurfaceType::Gravel) {
                col = (h & 1U) == 0U ? pal.gravel_a : pal.gravel_b;
            } else {
                // Off-track biome terrain / water / lava / clouds / galaxy starfield.
                bool painted_special = false;

                if (theme == f1_racer::TrackTheme::Galaxy) {
                    const wope::f32 neb =
                        std::sin(wx * 0.012F + std::cos(wy * 0.010F) * 1.4F) * 0.5F + 0.5F;
                    col = (neb > 0.62F) ? pal.accent_a : (((h & 7U) == 0U) ? pal.turf_b : pal.turf_a);
                    if ((h % 211U) == 0U) {
                        col = {246U, 248U, 255U, 255U};
                    } else if ((h % 317U) == 0U) {
                        col = {138U, 222U, 255U, 255U};
                    }
                    painted_special = true;
                } else if (theme == f1_racer::TrackTheme::Clouds) {
                    const wope::f32 drift = std::sin(wx * 0.016F) * std::cos(wy * 0.018F);
                    col = (drift > 0.15F) ? pal.turf_a : pal.turf_b;
                    if (has_feature_zones && track.feature_signed_distance({wx, wy}) < 0.0F) {
                        col = (h & 3U) == 0U ? pal.accent_b : pal.accent_a;
                    }
                    painted_special = true;
                } else if (pal.has_water_backdrop && has_land_zones) {
                    const wope::f32 land_sd = track.land_signed_distance({wx, wy});
                    if (land_sd > 3.5F) {
                        const bool ripple = ((px + py * 2U) & 15U) == 0U && (h & 3U) == 0U;
                        col = ripple ? wope::Color{112U, 206U, 232U, 255U}
                                     : (((px / 10U + py / 10U) & 1U) == 0U ? pal.water_a
                                                                           : pal.water_b);
                        painted_special = true;
                    } else if (land_sd > -3.5F) {
                        col = (land_sd > 0.5F) ? wope::Color{228U, 246U, 252U, 255U}
                                               : pal.gravel_a;
                        painted_special = true;
                    }
                } else if (has_feature_zones) {
                    const wope::f32 feat_sd = track.feature_signed_distance({wx, wy});
                    if (feat_sd < 0.0F) {
                        if (theme == f1_racer::TrackTheme::Volcano) {
                            const bool glow = ((px + py) & 7U) == 0U && (h & 1U) == 0U;
                            col = glow ? wope::Color{255U, 212U, 64U, 255U}
                                       : ((feat_sd < -8.0F) ? pal.water_a : pal.water_b);
                        } else if (theme == f1_racer::TrackTheme::Village) {
                            col = ((py / 6U) & 1U) == 0U ? pal.accent_a : pal.accent_b;
                        } else {
                            const bool glint = ((px + py) & 15U) == 0U && (h & 3U) == 0U;
                            col = glint ? wope::Color{146U, 214U, 240U, 255U}
                                        : ((feat_sd < -5.0F) ? pal.water_b : pal.water_a);
                        }
                        painted_special = true;
                    }
                }

                if (!painted_special) {
                    if (theme == f1_racer::TrackTheme::City) {
                        const bool grid_line = (px % 28U < 2U) || (py % 28U < 2U);
                        col = grid_line ? pal.turf_b : ((h & 3U) == 0U ? pal.turf_b : pal.turf_a);
                    } else if (theme == f1_racer::TrackTheme::Desert) {
                        const bool dune = (((px + py / 2U) / 18U) & 1U) == 0U;
                        col = dune ? pal.turf_a : pal.turf_b;
                    } else {
                        const bool stripe = (((px + py) / 22U) & 1U) == 0U;
                        col = (stripe ^ ((h & 7U) == 0U)) ? pal.turf_a : pal.turf_b;
                    }
                }
            }

            const bool allow_puddles = (!is_bridge && off_abs < road_hw - 2.5F);
            col = tint_ground_for_weather(col, weather, cell.surface, pal.is_ice_track, px, py, h,
                                          theme, allow_puddles);

            // Cast grounded directional shadow from elevated 3D overpass decks onto Layer 0 below.
            if (track.has_overpass) {
                const wope::f32 ov_shadow = overpass_shadow_factor_at(track, {wx, wy});
                if (ov_shadow < 0.999F) {
                    col = shade_color(col, ov_shadow);
                }
            }

            buf.set_pixel(static_cast<wope::i32>(px), static_cast<wope::i32>(py), col);
        }
    }

    // Crisp checkered Start/Finish line, sector lines, grid boxes, and Monaco crosswalks (1:1 sim px).
    if (!track.samples.empty()) {
        const f1_racer::SplineSample s0 = track.sample_at_distance(0.0F);
        const wope::i32 half_w = static_cast<wope::i32>(std::round(track.road_half_width));
        const wope::Color c_black = (theme == f1_racer::TrackTheme::Galaxy)
                                        ? wope::Color{24U, 26U, 46U, 255U}
                                        : wope::Color{18U, 20U, 24U, 255U};
        const wope::Color c_white = (theme == f1_racer::TrackTheme::Galaxy)
                                        ? wope::Color{124U, 242U, 255U, 255U}
                                        : wope::Color{244U, 246U, 250U, 255U};

        for (wope::i32 along = -5; along < 5; ++along) {
            const wope::f32 aw = static_cast<wope::f32>(along);
            for (wope::i32 lat = -half_w; lat <= half_w; ++lat) {
                const wope::f32 lw = static_cast<wope::f32>(lat);
                const wope::Vec2 p = s0.pos + s0.tangent * aw + s0.normal * lw;
                const wope::i32 gx = (along + 5) / 3;
                const wope::i32 gy = (lat + half_w) / 3;
                buf.set_pixel(static_cast<wope::i32>(std::lround(p.x)),
                              static_cast<wope::i32>(std::lround(p.y)),
                              ((gx + gy) & 1) == 0 ? c_white : c_black);
            }
        }

        // Dashed sector lines at 1/3 and 2/3 distance.
        const wope::Color sec_col = (theme == f1_racer::TrackTheme::Galaxy)
                                        ? wope::Color{216U, 108U, 252U, 255U}
                                        : wope::Color{202U, 210U, 218U, 255U};
        for (wope::u32 sec = 1U; sec <= 2U; ++sec) {
            const f1_racer::SplineSample ss = track.sample_at_distance(
                track.total_length * (static_cast<wope::f32>(sec) / 3.0F));
            if (ss.elevation > 0.25F) {
                continue;
            }
            for (wope::i32 lat = -half_w + 3; lat <= half_w - 3; ++lat) {
                if (((lat + 200) / 5) % 2 != 0) {
                    continue;
                }
                const wope::Vec2 p = ss.pos + ss.normal * static_cast<wope::f32>(lat);
                buf.set_pixel(static_cast<wope::i32>(std::lround(p.x)),
                              static_cast<wope::i32>(std::lround(p.y)), sec_col);
            }
        }

        // Starting grid U-boxes.
        const wope::Color grid_col = (theme == f1_racer::TrackTheme::Clouds)
                                         ? wope::Color{250U, 206U, 64U, 255U}
                                         : pal.line_white;
        for (const auto& slot : track.grid_slots) {
            const wope::Vec2 fwd = wope::angle_to_vec2(slot.heading);
            const wope::Vec2 right{-fwd.y, fwd.x};
            const wope::Vec2 fl = slot.pos + fwd * 9.0F - right * 6.0F;
            const wope::Vec2 fr = slot.pos + fwd * 9.0F + right * 6.0F;
            const wope::Vec2 bl = slot.pos - fwd * 3.0F - right * 6.0F;
            const wope::Vec2 br = slot.pos - fwd * 3.0F + right * 6.0F;
            stamp_sim_line_on_ground(buf, fl, fr, grid_col, 2);
            stamp_sim_line_on_ground(buf, fl, bl, grid_col, 2);
            stamp_sim_line_on_ground(buf, fr, br, grid_col, 2);
        }

        // City crosswalk stripes on Monaco.
        if (theme == f1_racer::TrackTheme::City) {
            const std::array<wope::f32, 3> xwalk_fracs = {0.22F, 0.52F, 0.79F};
            for (wope::f32 frac : xwalk_fracs) {
                const f1_racer::SplineSample xs = track.sample_at_distance(track.total_length * frac);
                for (wope::i32 lat = -half_w + 5; lat <= half_w - 5; lat += 7) {
                    const wope::f32 lw = static_cast<wope::f32>(lat);
                    stamp_sim_line_on_ground(buf, xs.pos + xs.normal * lw - xs.tangent * 3.5F,
                                             xs.pos + xs.normal * lw + xs.tangent * 3.5F,
                                             {226U, 230U, 236U, 255U}, 2);
                }
            }
        }
    }

    return wope::Texture3D{std::move(buf), false};
}

CircuitScene3D build_circuit_scene_3d(const f1_racer::TrackData& track,
                                      f1_racer::WeatherType weather) {
    CircuitScene3D scene{};
    scene.circuit_id = track.id;
    scene.weather = weather;
    scene.theme = track.palette.theme;
    scene.ground_texture = build_circuit_ground_texture_3d(track, weather);

    // Subdivided 16x12 ground mesh so perspective UV & near-plane clipping stay razor-sharp.
    constexpr wope::u32 kTilesX = 16U;
    constexpr wope::u32 kTilesZ = 12U;
    const wope::f32 dx = kWorldWidth / static_cast<wope::f32>(kTilesX);
    const wope::f32 dz = kWorldDepth / static_cast<wope::f32>(kTilesZ);
    const wope::f32 du = 1.0F / static_cast<wope::f32>(kTilesX);
    const wope::f32 dv = 1.0F / static_cast<wope::f32>(kTilesZ);
    const wope::Color white{255U, 255U, 255U, 255U};

    for (wope::u32 tz = 0U; tz < kTilesZ; ++tz) {
        const wope::f32 z0 = static_cast<wope::f32>(tz) * dz;
        const wope::f32 z1 = z0 + dz;
        const wope::f32 v0 = static_cast<wope::f32>(tz) * dv;
        const wope::f32 v1 = v0 + dv;
        for (wope::u32 tx = 0U; tx < kTilesX; ++tx) {
            const wope::f32 x0 = static_cast<wope::f32>(tx) * dx;
            const wope::f32 x1 = x0 + dx;
            const wope::f32 u0 = static_cast<wope::f32>(tx) * du;
            const wope::f32 u1 = u0 + du;
            // CCW upward-facing quad (+Y normal).
            scene.ground_mesh.append_quad(
                wope::Vertex3D{.position = {x0, 0.0F, z0}, .normal = {0.0F, 1.0F, 0.0F},
                               .uv = {u0, v0}, .color = white},
                wope::Vertex3D{.position = {x0, 0.0F, z1}, .normal = {0.0F, 1.0F, 0.0F},
                               .uv = {u0, v1}, .color = white},
                wope::Vertex3D{.position = {x1, 0.0F, z1}, .normal = {0.0F, 1.0F, 0.0F},
                               .uv = {u1, v1}, .color = white},
                wope::Vertex3D{.position = {x1, 0.0F, z0}, .normal = {0.0F, 1.0F, 0.0F},
                               .uv = {u1, v0}, .color = white});
        }
    }

    build_track_kerbs_and_barriers_3d(track, weather, scene);
    build_overpass_decks_and_ramps_3d(track, weather, scene);
    build_start_gantry_3d(track, scene);
    build_goal_fences_3d(track, scene);
    build_prop_instances_3d(track, scene);

    return scene;
}

}  // namespace f1_racer_3d
