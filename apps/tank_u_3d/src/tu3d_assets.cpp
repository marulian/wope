#include "tu3d_assets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "tu3d_components.hpp"
#include "wope/renderer/tilemap_mesh3d.hpp"

namespace tank_u_3d {

namespace {

constexpr wope::Color kTransparent{0U, 0U, 0U, 0U};

[[nodiscard]] wope::PixelBuffer make_brick_texture() {
    wope::PixelBuffer buf(16U, 16U, wope::Color{130U, 122U, 114U, 255U});
    const wope::Color mortar{108U, 102U, 96U, 255U};
    const wope::Color brick_hi{214U, 96U, 52U, 255U};
    const wope::Color brick_mid{184U, 72U, 34U, 255U};
    const wope::Color brick_alt{168U, 62U, 28U, 255U};
    const wope::Color brick_dark{122U, 42U, 18U, 255U};

    buf.clear(mortar);
    for (wope::i32 row = 0; row < 4; ++row) {
        const wope::i32 y0 = row * 4;
        const wope::i32 offset = (row % 2 == 0) ? 0 : 4;
        for (wope::i32 b = 0; b < 3; ++b) {
            const wope::i32 bx = b * 8 - offset;
            const wope::Color fill = ((row + b) % 2 == 0) ? brick_mid : brick_alt;
            for (wope::i32 dy = 1; dy < 4; ++dy) {
                for (wope::i32 dx = 1; dx < 8; ++dx) {
                    const wope::i32 px = (bx + dx + 16) % 16;
                    const wope::i32 py = y0 + dy;
                    wope::Color c = fill;
                    if (dy == 1) {
                        c = brick_hi;
                    } else if (dy == 3 || dx == 7) {
                        c = brick_dark;
                    }
                    buf.set_pixel(px, py, c);
                }
            }
        }
    }
    return buf;
}

[[nodiscard]] wope::PixelBuffer make_steel_texture() {
    wope::PixelBuffer buf(16U, 16U, wope::Color{170U, 178U, 190U, 255U});
    const wope::Color hi{238U, 244U, 252U, 255U};
    const wope::Color mid{178U, 188U, 200U, 255U};
    const wope::Color inner{156U, 166U, 180U, 255U};
    const wope::Color dark{92U, 100U, 114U, 255U};
    const wope::Color rivet{64U, 70U, 82U, 255U};

    buf.clear(mid);
    // Bevel border
    buf.fill_rect(0, 0, 16, 2, hi);
    buf.fill_rect(0, 0, 2, 16, hi);
    buf.fill_rect(0, 14, 16, 2, dark);
    buf.fill_rect(14, 0, 2, 16, dark);
    // Recessed inner armor plate
    buf.fill_rect(4, 4, 8, 8, inner);
    buf.stroke_rect(4, 4, 8, 8, dark);
    buf.fill_rect(5, 5, 6, 1, hi);
    buf.fill_rect(5, 5, 1, 6, hi);
    // Corner rivets
    buf.set_pixel(2, 2, rivet);
    buf.set_pixel(13, 2, rivet);
    buf.set_pixel(2, 13, rivet);
    buf.set_pixel(13, 13, rivet);
    return buf;
}

[[nodiscard]] wope::PixelBuffer make_water_texture(wope::u32 frame) {
    wope::PixelBuffer buf(16U, 16U, wope::Color{30U, 82U, 196U, 255U});
    const wope::Color deep{24U, 66U, 168U, 255U};
    const wope::Color mid{38U, 98U, 214U, 255U};
    const wope::Color wave{116U, 192U, 252U, 255U};
    const wope::Color foam{214U, 244U, 255U, 255U};

    const wope::i32 shift = static_cast<wope::i32>(frame * 5U);
    for (wope::i32 y = 0; y < 16; ++y) {
        for (wope::i32 x = 0; x < 16; ++x) {
            const wope::i32 sx = (x + shift + (y / 4) * 3) % 16;
            wope::Color c = ((x + y) % 4 == 0) ? deep : mid;
            if ((y == 2 || y == 10) && (sx >= 2 && sx <= 6)) {
                c = (sx == 4) ? foam : wave;
            } else if ((y == 6 || y == 14) && (sx >= 9 && sx <= 13)) {
                c = (sx == 11) ? foam : wave;
            }
            buf.set_pixel(x, y, c);
        }
    }
    return buf;
}

[[nodiscard]] wope::PixelBuffer make_ice_texture() {
    wope::PixelBuffer buf(16U, 16U, wope::Color{174U, 212U, 238U, 255U});
    const wope::Color base{164U, 204U, 232U, 255U};
    const wope::Color sheen{224U, 244U, 255U, 255U};
    const wope::Color glint{250U, 254U, 255U, 255U};
    const wope::Color edge{126U, 168U, 204U, 255U};

    buf.clear(base);
    buf.stroke_rect(0, 0, 16, 16, edge);
    for (wope::i32 i = 0; i < 16; ++i) {
        buf.set_pixel((i + 2) % 16, i, sheen);
        buf.set_pixel((i + 3) % 16, i, (i % 4 == 0) ? glint : sheen);
        buf.set_pixel((i + 10) % 16, i, sheen);
    }
    return buf;
}

[[nodiscard]] wope::PixelBuffer make_ground_texture() {
    wope::PixelBuffer buf(16U, 16U, wope::Color{54U, 58U, 66U, 255U});
    const wope::Color base{58U, 62U, 70U, 255U};
    const wope::Color seam{44U, 48U, 56U, 255U};
    const wope::Color grit{68U, 72U, 82U, 255U};
    const wope::Color dark_grit{50U, 54U, 62U, 255U};

    buf.clear(base);
    // Subtle paving seam along tile edges so perspective grid reads clearly.
    for (wope::i32 i = 0; i < 16; ++i) {
        buf.set_pixel(i, 0, seam);
        buf.set_pixel(0, i, seam);
    }
    buf.set_pixel(4, 5, grit);
    buf.set_pixel(11, 3, dark_grit);
    buf.set_pixel(9, 10, grit);
    buf.set_pixel(3, 13, dark_grit);
    buf.set_pixel(13, 12, grit);
    buf.set_pixel(7, 7, dark_grit);
    return buf;
}

[[nodiscard]] wope::PixelBuffer make_bank_texture() {
    wope::PixelBuffer buf(16U, 16U, wope::Color{84U, 92U, 96U, 255U});
    const wope::Color stone_hi{116U, 124U, 126U, 255U};
    const wope::Color stone_mid{86U, 94U, 98U, 255U};
    const wope::Color stone_dark{58U, 66U, 72U, 255U};
    const wope::Color moss{64U, 118U, 72U, 255U};

    buf.clear(stone_mid);
    buf.fill_rect(0, 0, 16, 3, stone_hi);
    buf.fill_rect(0, 12, 16, 4, stone_dark);
    for (wope::i32 x = 0; x < 16; x += 4) {
        buf.fill_rect(x, 3, 1, 9, stone_dark);
    }
    buf.fill_rect(2, 10, 4, 2, moss);
    buf.fill_rect(10, 11, 4, 2, moss);
    return buf;
}

[[nodiscard]] wope::PixelBuffer make_forest_texture() {
    wope::PixelBuffer buf(16U, 16U, kTransparent);
    const wope::Color hi{152U, 224U, 74U, 255U};
    const wope::Color mid{76U, 174U, 52U, 255U};
    const wope::Color dark{32U, 112U, 36U, 255U};

    for (wope::i32 y = 0; y < 16; ++y) {
        for (wope::i32 x = 0; x < 16; ++x) {
            const wope::i32 dx = x - 7;
            const wope::i32 dy = y - 7;
            const wope::i32 r2 = dx * dx + dy * dy;
            // Organic cutout silhouette with crisp pixel leaf clusters.
            if (r2 <= 54 || ((x + y) % 3 != 0 && r2 <= 68)) {
                wope::Color c = mid;
                if (((x * 3 + y * 5) & 7) == 0 || (dx + dy < -3 && r2 < 40)) {
                    c = hi;
                } else if (dx + dy > 4 || ((x * 5 + y * 3) & 7) == 1) {
                    c = dark;
                }
                buf.set_pixel(x, y, c);
            }
        }
    }
    buf.sanitize_in_place(wope::TextureAlphaMode::Cutout);
    return buf;
}

[[nodiscard]] wope::PixelBuffer make_tread_texture(wope::u32 frame) {
    wope::PixelBuffer buf(16U, 16U, wope::Color{56U, 58U, 64U, 255U});
    const wope::Color rubber{48U, 52U, 58U, 255U};
    const wope::Color cleat{104U, 110U, 120U, 255U};
    const wope::Color groove{26U, 28U, 34U, 255U};

    const wope::i32 offset = (frame % 2U == 0U) ? 0 : 2;
    for (wope::i32 y = 0; y < 16; ++y) {
        const wope::i32 row = (y + offset) & 3;
        const wope::Color c = (row == 0) ? cleat : ((row == 3) ? groove : rubber);
        buf.fill_rect(0, y, 16, 1, c);
    }
    return buf;
}

[[nodiscard]] TankMeshParts build_tank_mesh(TankKind kind, wope::u32 player_tier) {
    TankMeshParts parts{};

    // White/neutral base colors multiplied by DrawParams3D::tint per tank palette,
    // with shaded structural contrast baked into sub-parts!
    const wope::Color c_bright{255U, 255U, 255U, 255U};
    const wope::Color c_main{230U, 230U, 234U, 255U};
    const wope::Color c_mid{194U, 196U, 202U, 255U};
    const wope::Color c_dark{138U, 142U, 152U, 255U};
    const wope::Color c_metal{166U, 172U, 184U, 255U};
    const wope::Color c_lamp{255U, 246U, 196U, 255U};

    const bool is_fast = (kind == TankKind::Fast);
    const bool is_power = (kind == TankKind::Power);
    const bool is_armor = (kind == TankKind::Armor);
    const bool is_player = (kind == TankKind::Player);

    const wope::f32 track_x = is_armor ? 0.68F : (is_fast ? 0.58F : 0.63F);
    const wope::f32 track_hw = is_armor ? 0.23F : 0.19F;
    const wope::f32 track_hl = is_fast ? 0.84F : (is_armor ? 0.86F : 0.80F);
    const wope::f32 track_hh = is_armor ? 0.23F : 0.20F;

    // 1. Left & right track assemblies (textured with animated tread_tex).
    parts.treads.append_box({-track_x, track_hh, 0.0F}, {track_hw, track_hh, track_hl}, c_bright,
                            wope::box_face::kTopAndSides, {1.0F, 2.0F});
    parts.treads.append_box({track_x, track_hh, 0.0F}, {track_hw, track_hh, track_hl}, c_bright,
                            wope::box_face::kTopAndSides, {1.0F, 2.0F});

    // 2. Armored hull body (sloped upper glacis, fenders, rear engine vents, headlights).
    const wope::f32 hull_hw = is_armor ? 0.58F : (is_fast ? 0.48F : 0.52F);
    const wope::f32 hull_hl = is_fast ? 0.78F : 0.74F;
    parts.hull.append_box({0.0F, 0.28F, 0.02F}, {hull_hw, 0.16F, hull_hl}, c_mid,
                          wope::box_face::kTopAndSides);
    parts.hull.append_tapered_box({0.0F, 0.50F, 0.02F}, {hull_hw, 0.0F, hull_hl * 0.94F},
                                  {hull_hw * 0.84F, 0.0F, hull_hl * 0.78F}, 0.08F, c_main,
                                  wope::box_face::kTopAndSides);

    // Armored fender caps above treads.
    parts.hull.append_box({-track_x, track_hh * 2.0F + 0.03F, 0.0F},
                          {track_hw + 0.02F, 0.035F, track_hl * 0.96F}, c_dark,
                          wope::box_face::kTopAndSides);
    parts.hull.append_box({track_x, track_hh * 2.0F + 0.03F, 0.0F},
                          {track_hw + 0.02F, 0.035F, track_hl * 0.96F}, c_dark,
                          wope::box_face::kTopAndSides);

    // Front headlights (-Z face) and rear engine exhaust grill (+Z deck).
    parts.hull.append_box({-hull_hw * 0.65F, 0.43F, -hull_hl + 0.02F}, {0.07F, 0.055F, 0.05F},
                          c_lamp, wope::box_face::kTopAndSides);
    parts.hull.append_box({hull_hw * 0.65F, 0.43F, -hull_hl + 0.02F}, {0.07F, 0.055F, 0.05F},
                          c_lamp, wope::box_face::kTopAndSides);
    parts.hull.append_box({0.0F, 0.58F, hull_hl * 0.56F}, {hull_hw * 0.62F, 0.045F, 0.18F}, c_dark,
                          wope::box_face::kTopAndSides);

    if (is_fast) {
        // Swept scout tail fins.
        parts.hull.append_box({-track_x, 0.54F, 0.58F}, {0.06F, 0.12F, 0.22F}, c_bright,
                              wope::box_face::kTopAndSides);
        parts.hull.append_box({track_x, 0.54F, 0.58F}, {0.06F, 0.12F, 0.22F}, c_bright,
                              wope::box_face::kTopAndSides);
    } else if (is_armor || (is_player && player_tier >= 3U)) {
        // Heavy reactive side armor plates & front ram bumper.
        parts.hull.append_box({-(track_x + track_hw + 0.03F), 0.30F, 0.0F}, {0.045F, 0.15F, 0.62F},
                              c_bright, wope::box_face::kTopAndSides);
        parts.hull.append_box({(track_x + track_hw + 0.03F), 0.30F, 0.0F}, {0.045F, 0.15F, 0.62F},
                              c_bright, wope::box_face::kTopAndSides);
        parts.hull.append_box({0.0F, 0.26F, -(hull_hl + 0.05F)}, {hull_hw * 0.90F, 0.08F, 0.06F},
                              c_metal, wope::box_face::kTopAndSides);
    }

    // 3. Turret cupola + hatch + optional upgrades.
    const wope::f32 tur_hw = is_armor ? 0.46F : (is_power ? 0.42F : (is_fast ? 0.34F : 0.38F));
    const wope::f32 tur_hl = is_armor ? 0.48F : (is_power ? 0.44F : 0.40F);
    const wope::f32 tur_y = 0.72F;
    const wope::f32 tur_hh = is_armor ? 0.18F : 0.15F;

    parts.turret.append_tapered_box({0.0F, tur_y, 0.04F}, {tur_hw, 0.0F, tur_hl},
                                    {tur_hw * 0.80F, 0.0F, tur_hl * 0.82F}, tur_hh, c_bright,
                                    wope::box_face::kTopAndSides);
    // Commander cupola hatch.
    parts.turret.append_cylinder({0.08F, tur_y + tur_hh + 0.055F, 0.12F}, 0.14F, 0.11F, 6U, c_mid,
                                 true, false);
    // Rear turret ammo bustle.
    parts.turret.append_box({0.0F, tur_y + 0.02F, tur_hl + 0.09F}, {tur_hw * 0.64F, 0.10F, 0.10F},
                            c_dark, wope::box_face::kTopAndSides);
    if (is_player && player_tier >= 2U) {
        // Golden/bright commander chevron bar on turret roof.
        parts.turret.append_box({-0.14F, tur_y + tur_hh + 0.04F, -0.08F}, {0.10F, 0.045F, 0.14F},
                                c_lamp, wope::box_face::kTopAndSides);
    }

    // 4. Cannon barrel (mantlet + main tube + muzzle brake, extending along -Z).
    const wope::f32 barrel_len =
        is_power ? 0.96F : (is_player && player_tier >= 1U ? 0.92F : (is_fast ? 0.68F : 0.78F));
    const wope::f32 barrel_r = is_power || (is_player && player_tier >= 3U) ? 0.095F : 0.075F;
    const wope::f32 barrel_y = tur_y + 0.02F;
    const wope::f32 start_z = -tur_hl * 0.82F;

    // Gun mantlet collar.
    parts.barrel.append_box({0.0F, barrel_y, start_z}, {0.18F, 0.12F, 0.12F}, c_dark,
                            wope::box_face::kTopAndSides);
    // Main barrel shaft.
    parts.barrel.append_box({0.0F, barrel_y, start_z - barrel_len * 0.5F},
                            {barrel_r, barrel_r, barrel_len * 0.5F}, c_bright,
                            wope::box_face::kTopAndSides);
    // Muzzle brake tip.
    const wope::Color tip_col =
        (is_player && player_tier >= 3U) ? c_lamp : (is_power ? c_lamp : c_dark);
    parts.barrel.append_box({0.0F, barrel_y, start_z - barrel_len - 0.05F},
                            {barrel_r * 1.45F, barrel_r * 1.35F, 0.08F}, tip_col,
                            wope::box_face::kTopAndSides);

    return parts;
}

[[nodiscard]] wope::Mesh3D build_eagle_alive_mesh() {
    wope::Mesh3D m{};
    const wope::Color stone_dark{86U, 90U, 102U, 255U};
    const wope::Color stone_light{146U, 152U, 166U, 255U};
    const wope::Color gold_hi{255U, 232U, 148U, 255U};
    const wope::Color gold_mid{236U, 174U, 42U, 255U};
    const wope::Color gold_dark{168U, 106U, 20U, 255U};
    const wope::Color shield_col{218U, 52U, 42U, 255U};

    // Two-tier monument stone pedestal (2x2 footprint centered at 0,0).
    m.append_tapered_box({0.0F, 0.11F, 0.0F}, {0.94F, 0.0F, 0.94F}, {0.82F, 0.0F, 0.82F}, 0.11F,
                         stone_dark, wope::box_face::kTopAndSides);
    m.append_tapered_box({0.0F, 0.28F, 0.0F}, {0.72F, 0.0F, 0.72F}, {0.62F, 0.0F, 0.62F}, 0.07F,
                         stone_light, wope::box_face::kTopAndSides);

    // Sculpted Golden Eagle torso & chest emblem.
    m.append_tapered_box({0.0F, 0.68F, 0.04F}, {0.26F, 0.0F, 0.22F}, {0.34F, 0.0F, 0.24F}, 0.32F,
                         gold_mid, wope::box_face::kTopAndSides);
    m.append_box({0.0F, 0.66F, -0.18F}, {0.16F, 0.20F, 0.07F}, shield_col,
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 0.68F, 0.24F}, {0.18F, 0.24F, 0.08F}, gold_dark,
                 wope::box_face::kTopAndSides);

    // Spread layered golden wings (left & right).
    for (wope::f32 side : {-1.0F, 1.0F}) {
        m.append_box({side * 0.44F, 0.78F, 0.04F}, {0.22F, 0.22F, 0.12F}, gold_mid,
                     wope::box_face::kTopAndSides);
        m.append_box({side * 0.68F, 0.90F, 0.02F}, {0.18F, 0.26F, 0.10F}, gold_hi,
                     wope::box_face::kTopAndSides);
        m.append_box({side * 0.86F, 1.04F, 0.00F}, {0.12F, 0.22F, 0.08F}, gold_hi,
                     wope::box_face::kTopAndSides);
        // Talons on pedestal.
        m.append_box({side * 0.18F, 0.40F, -0.12F}, {0.09F, 0.07F, 0.14F}, gold_dark,
                     wope::box_face::kTopAndSides);
    }

    // Eagle head, golden crown crest, and beak pointing slightly North-up.
    m.append_box({0.0F, 1.12F, -0.02F}, {0.17F, 0.16F, 0.17F}, gold_hi,
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 1.28F, 0.04F}, {0.12F, 0.06F, 0.14F}, gold_mid,
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 1.10F, -0.22F}, {0.08F, 0.06F, 0.10F}, gold_dark,
                 wope::box_face::kTopAndSides);

    return m;
}

[[nodiscard]] wope::Mesh3D build_eagle_dead_mesh() {
    wope::Mesh3D m{};
    const wope::Color charred{46U, 44U, 48U, 255U};
    const wope::Color rubble{94U, 96U, 104U, 255U};
    const wope::Color dark_rubble{68U, 70U, 78U, 255U};
    const wope::Color ember{232U, 92U, 32U, 255U};

    // Cracked scorched pedestal base.
    m.append_tapered_box({0.0F, 0.10F, 0.0F}, {0.92F, 0.0F, 0.92F}, {0.82F, 0.0F, 0.82F}, 0.10F,
                         charred, wope::box_face::kTopAndSides);
    // Scattered rubble chunks & broken wing shards.
    m.append_box({-0.36F, 0.24F, 0.18F}, {0.26F, 0.12F, 0.22F}, rubble,
                 wope::box_face::kTopAndSides);
    m.append_box({0.34F, 0.22F, -0.14F}, {0.24F, 0.10F, 0.26F}, dark_rubble,
                 wope::box_face::kTopAndSides);
    m.append_box({-0.12F, 0.28F, -0.26F}, {0.18F, 0.14F, 0.16F}, rubble,
                 wope::box_face::kTopAndSides);
    m.append_box({0.14F, 0.20F, 0.30F}, {0.28F, 0.08F, 0.14F}, dark_rubble,
                 wope::box_face::kTopAndSides);
    // Glowing crater embers at center.
    m.append_box({0.0F, 0.22F, 0.0F}, {0.18F, 0.05F, 0.18F}, ember,
                 wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_tree_trunk_mesh() {
    wope::Mesh3D m{};
    const wope::Color bark{106U, 68U, 40U, 255U};
    const wope::Color root{82U, 52U, 30U, 255U};
    m.append_box({0.0F, 0.12F, 0.0F}, {0.18F, 0.12F, 0.18F}, root, wope::box_face::kTopAndSides);
    m.append_box({0.0F, 0.56F, 0.0F}, {0.12F, 0.44F, 0.12F}, bark, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_tree_canopy_mesh() {
    wope::Mesh3D m{};
    const wope::Color leaf_dark{212U, 224U, 206U, 255U};
    const wope::Color leaf_mid{240U, 248U, 236U, 255U};
    const wope::Color leaf_hi{255U, 255U, 255U, 255U};

    // Canopy sits above tank height (y = 0.96 .. 1.66) so tanks visibly drive underneath!
    m.append_box({0.0F, 1.12F, 0.0F}, {0.48F, 0.18F, 0.48F}, leaf_dark, wope::box_face::kAll);
    m.append_box({0.0F, 1.38F, 0.0F}, {0.39F, 0.15F, 0.39F}, leaf_mid,
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 1.57F, 0.0F}, {0.24F, 0.09F, 0.24F}, leaf_hi,
                 wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_bullet_mesh(bool piercing) {
    wope::Mesh3D m{};
    const wope::Color tip = piercing ? wope::Color{120U, 238U, 255U, 255U}
                                     : wope::Color{255U, 246U, 196U, 255U};
    const wope::Color body = piercing ? wope::Color{255U, 255U, 255U, 255U}
                                      : wope::Color{255U, 178U, 64U, 255U};
    const wope::Color trail = piercing ? wope::Color{64U, 196U, 255U, 255U}
                                       : wope::Color{242U, 88U, 36U, 255U};

    // Oriented along -Z (forward).
    m.append_octahedron({0.0F, 0.0F, -0.14F}, {0.12F, 0.12F, 0.22F}, tip);
    m.append_box({0.0F, 0.0F, 0.04F}, {0.10F, 0.10F, 0.16F}, body, wope::box_face::kAll);
    m.append_box({0.0F, 0.0F, 0.24F}, {0.06F, 0.06F, 0.12F}, trail, wope::box_face::kAll);
    return m;
}

[[nodiscard]] wope::Mesh3D build_spawn_star_mesh() {
    wope::Mesh3D m{};
    const wope::Color core{255U, 255U, 236U, 255U};
    const wope::Color ray{252U, 212U, 92U, 255U};
    m.append_octahedron({0.0F, 0.0F, 0.0F}, {0.36F, 0.36F, 0.36F}, core);
    m.append_octahedron({0.0F, 0.0F, 0.0F}, {0.82F, 0.16F, 0.16F}, ray);
    m.append_octahedron({0.0F, 0.0F, 0.0F}, {0.16F, 0.82F, 0.16F}, ray);
    m.append_octahedron({0.0F, 0.0F, 0.0F}, {0.16F, 0.16F, 0.82F}, ray);
    return m;
}

[[nodiscard]] wope::Mesh3D build_shield_dome_mesh() {
    wope::Mesh3D m{};
    const wope::Color shell{144U, 236U, 255U, 255U};
    const wope::Color crown{255U, 255U, 255U, 255U};
    m.append_cylinder({0.0F, 0.52F, 0.0F}, 1.12F, 0.88F, 8U, shell, false, false);
    m.append_cylinder({0.0F, 1.02F, 0.0F}, 0.86F, 0.22F, 8U, crown, true, false);
    return m;
}

[[nodiscard]] wope::Mesh3D build_powerup_icon_mesh(PowerUpKind kind) {
    wope::Mesh3D m{};
    switch (kind) {
        case PowerUpKind::Star:
            m.append_octahedron({0.0F, 0.0F, 0.0F}, {0.55F, 0.22F, 0.22F}, kColGold);
            m.append_octahedron({0.0F, 0.0F, 0.0F}, {0.22F, 0.55F, 0.22F}, kColGoldLight);
            m.append_octahedron({0.0F, 0.0F, 0.0F}, {0.22F, 0.22F, 0.55F}, kColGold);
            break;
        case PowerUpKind::Helmet:
            m.append_cylinder({0.0F, -0.08F, 0.0F}, 0.48F, 0.14F, 8U, kColCyanDark, true, true);
            m.append_cylinder({0.0F, 0.12F, 0.0F}, 0.38F, 0.32F, 8U, kColCyan, true, false);
            m.append_box({0.0F, 0.04F, -0.36F}, {0.22F, 0.08F, 0.12F}, kColWhite);
            break;
        case PowerUpKind::Shovel:
            m.append_box({0.0F, 0.22F, 0.0F}, {0.09F, 0.34F, 0.09F}, kColGold);
            m.append_box({0.0F, 0.52F, 0.0F}, {0.24F, 0.07F, 0.09F}, kColGoldLight);
            m.append_tapered_box({0.0F, -0.22F, 0.0F}, {0.16F, 0.0F, 0.08F},
                                 {0.34F, 0.0F, 0.12F}, 0.24F, kColSilver);
            break;
        case PowerUpKind::Clock:
            m.append_cylinder({0.0F, 0.0F, 0.0F}, 0.44F, 0.22F, 8U, kColGold, true, true);
            m.append_cylinder({0.0F, 0.02F, 0.0F}, 0.34F, 0.24F, 8U, kColWhite, true, true);
            m.append_box({0.0F, 0.16F, -0.10F}, {0.05F, 0.04F, 0.18F}, kColRed);
            m.append_box({0.10F, 0.16F, 0.0F}, {0.14F, 0.04F, 0.05F}, kColBlack);
            break;
        case PowerUpKind::Grenade:
            m.append_octahedron({0.0F, -0.04F, 0.0F}, {0.38F, 0.44F, 0.38F}, kColRed);
            m.append_box({0.0F, 0.38F, 0.0F}, {0.12F, 0.12F, 0.12F}, kColGold);
            m.append_box({0.14F, 0.44F, 0.0F}, {0.12F, 0.05F, 0.06F}, kColGoldLight);
            break;
        case PowerUpKind::ExtraLife:
            // Miniature emerald hero tank trophy!
            m.append_box({-0.30F, -0.16F, 0.0F}, {0.10F, 0.12F, 0.36F}, kColGreenDark);
            m.append_box({0.30F, -0.16F, 0.0F}, {0.10F, 0.12F, 0.36F}, kColGreenDark);
            m.append_box({0.0F, -0.06F, 0.0F}, {0.26F, 0.14F, 0.32F}, kColGreen);
            m.append_box({0.0F, 0.14F, 0.02F}, {0.18F, 0.12F, 0.18F}, kColWhite);
            m.append_box({0.0F, 0.16F, -0.28F}, {0.05F, 0.05F, 0.24F}, kColGreen);
            break;
        default:
            break;
    }
    return m;
}

[[nodiscard]] wope::Mesh3D build_explosive_barrel_mesh() {
    wope::Mesh3D m{};
    const wope::Color drum_red{214U, 46U, 36U, 255U};
    const wope::Color drum_dark{146U, 26U, 22U, 255U};
    const wope::Color hazard_yellow{248U, 204U, 46U, 255U};
    const wope::Color rim_steel{74U, 78U, 88U, 255U};
    const wope::Color cap_dark{42U, 44U, 52U, 255U};

    // Main cylindrical steel hazard drum (base at y=0, height=1.08).
    m.append_cylinder({0.0F, 0.54F, 0.0F}, 0.42F, 1.04F, 8U, drum_red, true, false);
    // Bold yellow warning band around midsection.
    m.append_cylinder({0.0F, 0.54F, 0.0F}, 0.445F, 0.24F, 8U, hazard_yellow, false, false);
    // Rolled dark steel reinforcement ribs & top/bottom collars.
    m.append_cylinder({0.0F, 0.06F, 0.0F}, 0.45F, 0.10F, 8U, rim_steel, true, false);
    m.append_cylinder({0.0F, 0.34F, 0.0F}, 0.455F, 0.055F, 8U, drum_dark, false, false);
    m.append_cylinder({0.0F, 0.74F, 0.0F}, 0.455F, 0.055F, 8U, drum_dark, false, false);
    m.append_cylinder({0.0F, 1.04F, 0.0F}, 0.45F, 0.09F, 8U, rim_steel, true, false);
    // Top bung cap & valve plug.
    m.append_cylinder({0.14F, 1.11F, -0.10F}, 0.08F, 0.08F, 5U, cap_dark, true, false);
    m.append_cylinder({-0.14F, 1.10F, 0.12F}, 0.055F, 0.06F, 5U, hazard_yellow, true, false);
    // Hazard diamond emblems on front/back.
    m.append_octahedron({0.0F, 0.54F, 0.44F}, {0.14F, 0.14F, 0.05F}, drum_dark);
    m.append_octahedron({0.0F, 0.54F, -0.44F}, {0.14F, 0.14F, 0.05F}, drum_dark);
    return m;
}

[[nodiscard]] wope::Mesh3D build_supply_crate_mesh() {
    wope::Mesh3D m{};
    const wope::Color plank_light{188U, 144U, 88U, 255U};
    const wope::Color plank_mid{156U, 114U, 66U, 255U};
    const wope::Color frame_dark{104U, 72U, 38U, 255U};
    const wope::Color band_steel{88U, 96U, 108U, 255U};
    const wope::Color stencil_olive{96U, 134U, 74U, 255U};

    // Core wooden crate box (base at y=0, height=0.96).
    m.append_box({0.0F, 0.48F, 0.0F}, {0.48F, 0.48F, 0.48F}, plank_mid,
                 wope::box_face::kTopAndSides);
    // Raised top lid & bottom skid rails.
    m.append_box({0.0F, 0.94F, 0.0F}, {0.52F, 0.06F, 0.52F}, plank_light,
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 0.06F, 0.0F}, {0.52F, 0.06F, 0.52F}, frame_dark,
                 wope::box_face::kTopAndSides);
    // Vertical timber corner posts.
    for (wope::f32 sx : {-0.46F, 0.46F}) {
        for (wope::f32 sz : {-0.46F, 0.46F}) {
            m.append_box({sx, 0.50F, sz}, {0.075F, 0.46F, 0.075F}, frame_dark,
                         wope::box_face::kTopAndSides);
        }
    }
    // Steel reinforcement straps wrapping X & Z faces.
    m.append_box({0.0F, 0.50F, 0.0F}, {0.525F, 0.08F, 0.10F}, band_steel,
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 0.50F, 0.0F}, {0.10F, 0.08F, 0.525F}, band_steel,
                 wope::box_face::kTopAndSides);
    // Military supply stencil plate on lid.
    m.append_box({0.0F, 1.01F, 0.0F}, {0.26F, 0.025F, 0.16F}, stencil_olive,
                 wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_sandbag_barricade_mesh() {
    wope::Mesh3D m{};
    const wope::Color bag_light{198U, 178U, 134U, 255U};
    const wope::Color bag_mid{172U, 150U, 108U, 255U};
    const wope::Color bag_dark{142U, 122U, 86U, 255U};
    const wope::Color stake{92U, 66U, 40U, 255U};

    // Row 1 (base layer, 3 sturdy beveled burlap bags).
    m.append_tapered_box({-0.38F, 0.14F, 0.10F}, {0.26F, 0.0F, 0.24F}, {0.21F, 0.0F, 0.18F},
                         0.14F, bag_dark, wope::box_face::kTopAndSides);
    m.append_tapered_box({0.0F, 0.14F, -0.06F}, {0.28F, 0.0F, 0.25F}, {0.23F, 0.0F, 0.19F},
                         0.14F, bag_mid, wope::box_face::kTopAndSides);
    m.append_tapered_box({0.38F, 0.14F, 0.10F}, {0.26F, 0.0F, 0.24F}, {0.21F, 0.0F, 0.18F},
                         0.14F, bag_dark, wope::box_face::kTopAndSides);
    // Row 2 (staggered middle course).
    m.append_tapered_box({-0.22F, 0.39F, 0.04F}, {0.27F, 0.0F, 0.23F}, {0.22F, 0.0F, 0.17F},
                         0.13F, bag_mid, wope::box_face::kTopAndSides);
    m.append_tapered_box({0.24F, 0.39F, 0.02F}, {0.27F, 0.0F, 0.23F}, {0.22F, 0.0F, 0.17F},
                         0.13F, bag_light, wope::box_face::kTopAndSides);
    // Row 3 (crest bags).
    m.append_tapered_box({0.0F, 0.63F, 0.02F}, {0.30F, 0.0F, 0.21F}, {0.24F, 0.0F, 0.15F},
                         0.12F, bag_light, wope::box_face::kTopAndSides);
    // Wooden support stakes at ends.
    m.append_box({-0.60F, 0.34F, 0.0F}, {0.055F, 0.34F, 0.055F}, stake,
                 wope::box_face::kTopAndSides);
    m.append_box({0.60F, 0.34F, 0.0F}, {0.055F, 0.34F, 0.055F}, stake,
                 wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_watch_tower_mesh() {
    wope::Mesh3D m{};
    const wope::Color timber{122U, 84U, 48U, 255U};
    const wope::Color timber_dark{86U, 58U, 34U, 255U};
    const wope::Color deck_wood{162U, 122U, 74U, 255U};
    const wope::Color armor_steel{116U, 124U, 138U, 255U};
    const wope::Color roof_steel{82U, 92U, 108U, 255U};
    const wope::Color beacon_amber{252U, 168U, 48U, 255U};

    // Four stout outpost support stilts (y = 0 .. 1.38).
    for (wope::f32 sx : {-0.44F, 0.44F}) {
        for (wope::f32 sz : {-0.44F, 0.44F}) {
            m.append_box({sx, 0.69F, sz}, {0.08F, 0.69F, 0.08F}, timber,
                         wope::box_face::kTopAndSides);
        }
    }
    // Mid-height horizontal cross-braces.
    m.append_box({0.0F, 0.68F, -0.44F}, {0.44F, 0.055F, 0.055F}, timber_dark,
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 0.68F, 0.44F}, {0.44F, 0.055F, 0.055F}, timber_dark,
                 wope::box_face::kTopAndSides);
    m.append_box({-0.44F, 0.68F, 0.0F}, {0.055F, 0.055F, 0.44F}, timber_dark,
                 wope::box_face::kTopAndSides);
    m.append_box({0.44F, 0.68F, 0.0F}, {0.055F, 0.055F, 0.44F}, timber_dark,
                 wope::box_face::kTopAndSides);

    // Elevated lookout platform floor at y = 1.40.
    m.append_box({0.0F, 1.40F, 0.0F}, {0.62F, 0.07F, 0.62F}, deck_wood,
                 wope::box_face::kTopAndSides);

    // Waist-high armored parapet walls around platform (y = 1.47 .. 1.78).
    m.append_box({0.0F, 1.62F, -0.56F}, {0.60F, 0.15F, 0.06F}, armor_steel,
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 1.62F, 0.56F}, {0.60F, 0.15F, 0.06F}, armor_steel,
                 wope::box_face::kTopAndSides);
    m.append_box({-0.56F, 1.62F, 0.0F}, {0.06F, 0.15F, 0.52F}, armor_steel,
                 wope::box_face::kTopAndSides);
    m.append_box({0.56F, 1.62F, 0.0F}, {0.06F, 0.15F, 0.52F}, armor_steel,
                 wope::box_face::kTopAndSides);

    // Corner roof posts (y = 1.74 .. 2.12).
    for (wope::f32 sx : {-0.50F, 0.50F}) {
        for (wope::f32 sz : {-0.50F, 0.50F}) {
            m.append_box({sx, 1.94F, sz}, {0.055F, 0.20F, 0.055F}, timber_dark,
                         wope::box_face::kTopAndSides);
        }
    }

    // Sloped tactical canopy roof + beacon mast cone (total height ~2.55!).
    m.append_tapered_box({0.0F, 2.20F, 0.0F}, {0.70F, 0.0F, 0.70F}, {0.34F, 0.0F, 0.34F}, 0.12F,
                         roof_steel, wope::box_face::kTopAndSides);
    m.append_cone({0.0F, 2.32F, 0.0F}, 0.16F, 0.26F, 6, beacon_amber, true);
    return m;
}

[[nodiscard]] wope::Mesh3D build_brick_collapse_mesh() {
    wope::Mesh3D m{};
    const wope::Color brick_a{196U, 78U, 38U, 255U};
    const wope::Color brick_b{156U, 58U, 26U, 255U};
    const wope::Color mortar{112U, 106U, 98U, 255U};
    m.append_box({-0.16F, 0.26F, -0.10F}, {0.28F, 0.26F, 0.32F}, brick_a,
                 wope::box_face::kTopAndSides);
    m.append_box({0.20F, 0.24F, 0.14F}, {0.26F, 0.24F, 0.28F}, brick_b,
                 wope::box_face::kTopAndSides);
    m.append_box({0.02F, 0.66F, -0.02F}, {0.34F, 0.24F, 0.34F}, brick_a,
                 wope::box_face::kTopAndSides);
    m.append_box({0.0F, 0.48F, 0.0F}, {0.38F, 0.06F, 0.38F}, mortar, wope::box_face::kTopAndSides);
    return m;
}

[[nodiscard]] wope::Mesh3D build_muzzle_flash_mesh() {
    wope::Mesh3D m{};
    const wope::Color core{255U, 252U, 218U, 255U};
    const wope::Color flare{255U, 168U, 48U, 255U};
    m.append_octahedron({0.0F, 0.0F, -0.14F}, {0.24F, 0.24F, 0.42F}, flare);
    m.append_octahedron({0.0F, 0.0F, -0.06F}, {0.16F, 0.16F, 0.24F}, core);
    return m;
}

[[nodiscard]] GiantMeshParts build_giant_enemy_mesh() {
    GiantMeshParts g{};

    const wope::Color armor_dark{40U, 42U, 52U, 255U};
    const wope::Color armor_mid{66U, 70U, 84U, 255U};
    const wope::Color armor_light{104U, 112U, 128U, 255U};
    const wope::Color steel_piston{166U, 174U, 190U, 255U};
    const wope::Color crimson{204U, 38U, 42U, 255U};
    const wope::Color crimson_dark{128U, 22U, 26U, 255U};
    const wope::Color hazard_gold{244U, 176U, 42U, 255U};
    const wope::Color visor_glow{255U, 64U, 52U, 255U};

    // 1. Pelvis / heavy armored waist chassis (origin at hip joint height).
    g.pelvis.append_tapered_box({0.0F, 0.04F, 0.0F}, {0.50F, 0.0F, 0.36F}, {0.58F, 0.0F, 0.40F},
                                0.16F, armor_dark, wope::box_face::kTopAndSides);
    g.pelvis.append_box({0.0F, -0.06F, -0.26F}, {0.24F, 0.16F, 0.14F}, crimson,
                        wope::box_face::kTopAndSides);
    g.pelvis.append_box({0.0F, 0.16F, 0.0F}, {0.56F, 0.05F, 0.38F}, hazard_gold,
                        wope::box_face::kTopAndSides);

    // 2. Massive dreadnought torso (pivot at lower spine y=0, extends up to y=1.02).
    g.torso.append_tapered_box({0.0F, 0.48F, 0.02F}, {0.52F, 0.0F, 0.36F}, {0.78F, 0.0F, 0.48F},
                               0.48F, armor_mid, wope::box_face::kTopAndSides);
    // Sloped crimson chest armor plates & glowing reactor core slit.
    g.torso.append_tapered_box({0.0F, 0.56F, -0.36F}, {0.48F, 0.0F, 0.14F}, {0.62F, 0.0F, 0.18F},
                               0.32F, crimson, wope::box_face::kTopAndSides);
    g.torso.append_box({0.0F, 0.54F, -0.52F}, {0.22F, 0.14F, 0.06F}, visor_glow,
                       wope::box_face::kTopAndSides);
    // Heavy upper cowl / neck collar.
    g.torso.append_box({0.0F, 0.96F, 0.04F}, {0.54F, 0.10F, 0.40F}, armor_dark,
                       wope::box_face::kTopAndSides);
    // Twin industrial reactor exhaust smokestacks on back (+Z).
    g.torso.append_cylinder({-0.36F, 0.84F, 0.44F}, 0.13F, 0.72F, 8U, armor_dark, true, false);
    g.torso.append_cylinder({0.36F, 0.84F, 0.44F}, 0.13F, 0.72F, 8U, armor_dark, true, false);
    g.torso.append_cylinder({-0.36F, 1.22F, 0.44F}, 0.15F, 0.10F, 8U, crimson_dark, true, false);
    g.torso.append_cylinder({0.36F, 1.22F, 0.44F}, 0.15F, 0.10F, 8U, crimson_dark, true, false);
    // Back reactor pack.
    g.torso.append_box({0.0F, 0.48F, 0.44F}, {0.36F, 0.34F, 0.18F}, armor_light,
                       wope::box_face::kTopAndSides);

    // 3. Menacing armored dreadnought head (pivot at neck y=0, extends to y=0.46).
    g.head.append_tapered_box({0.0F, 0.22F, 0.0F}, {0.32F, 0.0F, 0.32F}, {0.26F, 0.0F, 0.28F},
                              0.22F, armor_dark, wope::box_face::kTopAndSides);
    // Armored brow crest & crown ridge.
    g.head.append_box({0.0F, 0.40F, -0.04F}, {0.14F, 0.09F, 0.30F}, crimson,
                      wope::box_face::kTopAndSides);
    // Twin horn fins on sides of helmet.
    g.head.append_cone({-0.30F, 0.24F, 0.02F}, 0.08F, 0.28F, 5, hazard_gold, true);
    g.head.append_cone({0.30F, 0.24F, 0.02F}, 0.08F, 0.28F, 5, hazard_gold, true);

    // 4. Emissive crimson visor (drawn unlit/emissive at same transform as head!).
    g.visor.append_box({0.0F, 0.22F, -0.32F}, {0.24F, 0.075F, 0.06F}, visor_glow,
                       wope::box_face::kAll);
    g.visor.append_octahedron({0.0F, 0.22F, -0.37F}, {0.10F, 0.06F, 0.05F},
                              wope::Color{255U, 214U, 182U, 255U});

    // 5. Left & right oversized pauldrons (pivoted at shoulder socket).
    const auto build_pauldron = [&](wope::Mesh3D& out, wope::f32 side) {
        out.append_tapered_box({side * 0.12F, 0.12F, 0.0F}, {0.34F, 0.0F, 0.36F},
                               {0.26F, 0.0F, 0.28F}, 0.22F, crimson, wope::box_face::kTopAndSides);
        out.append_box({side * 0.18F, 0.30F, 0.0F}, {0.22F, 0.06F, 0.30F}, hazard_gold,
                       wope::box_face::kTopAndSides);
        out.append_cone({side * 0.28F, 0.32F, 0.0F}, 0.09F, 0.22F, 5, armor_light, true);
    };
    build_pauldron(g.shoulder_l, -1.0F);
    build_pauldron(g.shoulder_r, 1.0F);

    // 6. Upper arm (pivot at shoulder socket, extends downward along -Y to -0.52).
    g.upper_arm.append_box({0.0F, -0.24F, 0.0F}, {0.19F, 0.26F, 0.19F}, armor_mid,
                           wope::box_face::kAll);
    g.upper_arm.append_cylinder({0.0F, -0.26F, 0.16F}, 0.07F, 0.44F, 6U, steel_piston, true, true);
    g.upper_arm.append_sphere({0.0F, -0.50F, 0.0F}, 0.18F, 4, 6, armor_dark);

    // 7. Forearm / heavy siege crusher gauntlet (pivot at elbow, extends to -0.58).
    g.forearm.append_tapered_box({0.0F, -0.26F, -0.04F}, {0.26F, 0.0F, 0.28F},
                                 {0.20F, 0.0F, 0.21F}, 0.26F, armor_dark, wope::box_face::kAll);
    g.forearm.append_box({0.0F, -0.34F, -0.24F}, {0.22F, 0.18F, 0.08F}, crimson,
                         wope::box_face::kAll);
    // Crushing fist & knuckles.
    g.forearm.append_box({0.0F, -0.54F, -0.06F}, {0.24F, 0.13F, 0.24F}, armor_light,
                         wope::box_face::kAll);
    g.forearm.append_box({0.0F, -0.58F, -0.24F}, {0.20F, 0.07F, 0.08F}, hazard_gold,
                         wope::box_face::kAll);

    // 8. Heavy hydraulic thigh (pivot at hip socket, extends downward to -0.58).
    g.thigh.append_tapered_box({0.0F, -0.28F, 0.0F}, {0.22F, 0.0F, 0.24F}, {0.26F, 0.0F, 0.28F},
                               0.28F, armor_mid, wope::box_face::kAll);
    g.thigh.append_box({0.0F, -0.28F, -0.24F}, {0.16F, 0.22F, 0.07F}, crimson_dark,
                       wope::box_face::kAll);
    g.thigh.append_sphere({0.0F, -0.56F, 0.0F}, 0.20F, 4, 6, steel_piston);

    // 9. Armored shin + massive stomping mech boot (pivot at knee, bottom at y = -0.60).
    g.shin_foot.append_tapered_box({0.0F, -0.24F, 0.02F}, {0.26F, 0.0F, 0.28F},
                                   {0.20F, 0.0F, 0.22F}, 0.24F, armor_dark, wope::box_face::kAll);
    g.shin_foot.append_box({0.0F, -0.14F, -0.22F}, {0.19F, 0.14F, 0.08F}, crimson,
                           wope::box_face::kAll);
    // Wide stomping foot sole & front armored toe claws (rests at y = -0.60).
    g.shin_foot.append_box({0.0F, -0.52F, -0.08F}, {0.28F, 0.08F, 0.40F}, armor_light,
                           wope::box_face::kAll);
    g.shin_foot.append_box({-0.16F, -0.54F, -0.44F}, {0.08F, 0.06F, 0.14F}, hazard_gold,
                           wope::box_face::kAll);
    g.shin_foot.append_box({0.16F, -0.54F, -0.44F}, {0.08F, 0.06F, 0.14F}, hazard_gold,
                           wope::box_face::kAll);

    return g;
}

}  // namespace

void Assets3D::build() {
    brick_tex = wope::Texture3D{make_brick_texture(), true};
    steel_tex = wope::Texture3D{make_steel_texture(), true};
    for (wope::u32 f = 0U; f < 3U; ++f) {
        water_tex[f] = wope::Texture3D{make_water_texture(f), true};
    }
    ice_tex = wope::Texture3D{make_ice_texture(), true};
    ground_tex = wope::Texture3D{make_ground_texture(), true};
    bank_tex = wope::Texture3D{make_bank_texture(), true};
    forest_tex = wope::Texture3D{make_forest_texture(), false};
    for (wope::u32 f = 0U; f < 2U; ++f) {
        tread_tex[f] = wope::Texture3D{make_tread_texture(f), true};
    }

    for (wope::u32 tier = 0U; tier < 4U; ++tier) {
        player_tanks[tier] = build_tank_mesh(TankKind::Player, tier);
    }
    basic_enemy = build_tank_mesh(TankKind::Basic, 0U);
    fast_enemy = build_tank_mesh(TankKind::Fast, 0U);
    power_enemy = build_tank_mesh(TankKind::Power, 0U);
    armor_enemy = build_tank_mesh(TankKind::Armor, 0U);

    giant_enemy = build_giant_enemy_mesh();

    prop_meshes[static_cast<wope::usize>(PropKind::ExplosiveBarrel)] =
        build_explosive_barrel_mesh();
    prop_meshes[static_cast<wope::usize>(PropKind::SupplyCrate)] = build_supply_crate_mesh();
    prop_meshes[static_cast<wope::usize>(PropKind::SandbagBarricade)] =
        build_sandbag_barricade_mesh();
    prop_meshes[static_cast<wope::usize>(PropKind::WatchTower)] = build_watch_tower_mesh();
    brick_collapse_mesh = build_brick_collapse_mesh();
    muzzle_flash_mesh = build_muzzle_flash_mesh();

    eagle_alive = build_eagle_alive_mesh();
    eagle_dead = build_eagle_dead_mesh();
    tree_trunk = build_tree_trunk_mesh();
    tree_canopy = build_tree_canopy_mesh();
    bullet_shell = build_bullet_mesh(false);
    bullet_piercing = build_bullet_mesh(true);
    spawn_star = build_spawn_star_mesh();
    shield_dome = build_shield_dome_mesh();

    player_gem.clear();
    player_gem.append_octahedron({0.0F, 0.0F, 0.0F}, {0.55F, 0.72F, 0.55F},
                                 wope::Color{255U, 255U, 255U, 255U});

    explosion_core.clear();
    // Bright incandescent central burst + diagonal flame spikes protruding outward.
    explosion_core.append_octahedron({0.0F, 0.08F, 0.0F}, {0.58F, 0.62F, 0.58F},
                                     wope::Color{255U, 252U, 224U, 255U});
    explosion_core.append_octahedron({0.34F, 0.22F, 0.20F}, {0.34F, 0.34F, 0.34F},
                                     wope::Color{255U, 224U, 102U, 255U});
    explosion_core.append_octahedron({-0.30F, 0.26F, -0.22F}, {0.32F, 0.32F, 0.32F},
                                     wope::Color{255U, 224U, 102U, 255U});

    explosion_outer.clear();
    // Multi-lobe turbulent 3D fireball (orange/crimson lobes + dark smoke plume puffs) so explosions have rich 3D depth.
    explosion_outer.append_octahedron({0.0F, 0.0F, 0.0F}, {0.72F, 0.58F, 0.72F},
                                      wope::Color{252U, 134U, 36U, 255U});
    explosion_outer.append_octahedron({0.46F, -0.06F, 0.32F}, {0.46F, 0.40F, 0.46F},
                                      wope::Color{232U, 68U, 24U, 255U});
    explosion_outer.append_octahedron({-0.44F, 0.02F, 0.34F}, {0.44F, 0.38F, 0.44F},
                                      wope::Color{248U, 114U, 32U, 255U});
    explosion_outer.append_octahedron({0.38F, 0.14F, -0.42F}, {0.42F, 0.42F, 0.42F},
                                      wope::Color{216U, 52U, 22U, 255U});
    explosion_outer.append_octahedron({-0.40F, 0.18F, -0.36F}, {0.44F, 0.44F, 0.44F},
                                      wope::Color{252U, 166U, 52U, 255U});
    explosion_outer.append_octahedron({0.0F, 0.52F, 0.0F}, {0.42F, 0.36F, 0.42F},
                                      wope::Color{255U, 204U, 72U, 255U});

    powerup_pedestal.clear();
    powerup_pedestal.append_cylinder({0.0F, 0.06F, 0.0F}, 0.66F, 0.12F, 8U,
                                     wope::Color{58U, 66U, 82U, 255U}, true, false);
    powerup_pedestal.append_cylinder({0.0F, 0.13F, 0.0F}, 0.48F, 0.06F, 8U,
                                     wope::Color{242U, 198U, 78U, 255U}, true, false);

    for (wope::u32 i = 0U; i < static_cast<wope::u32>(PowerUpKind::Count); ++i) {
        powerup_icons[i] = build_powerup_icon_mesh(static_cast<PowerUpKind>(i));
    }
}

TankPalette3D tank_palette_for(const TankComponent& tank) noexcept {
    if (tank.is_player) {
        switch (tank.player_index % kMaxPlayers) {
            case 0U:
                return {kColGoldLight, kColGold, kColGoldDark, kColWhite};
            case 1U:
                return {{174U, 248U, 174U, 255U}, kColGreen, kColGreenDark, kColWhite};
            case 2U:
                return {{178U, 238U, 255U, 255U}, kColCyan, kColCyanDark, kColWhite};
            case 3U:
                return {{255U, 186U, 228U, 255U}, kColCoral, {144U, 36U, 108U, 255U}, kColWhite};
            default:
                return {kColGoldLight, kColGold, kColGoldDark, kColWhite};
        }
    }

    if (tank.is_bonus && (static_cast<int>(tank.bonus_blink_timer * 6.0F) % 2 == 1)) {
        return {kColGoldLight, kColRed, kColRedDark, kColGoldLight};
    }

    switch (tank.kind) {
        case TankKind::Basic:
            return {kColWhite, kColSilver, kColSilverDark, kColWhite};
        case TankKind::Fast:
            return {{182U, 242U, 255U, 255U}, kColCyan, kColCyanDark, kColWhite};
        case TankKind::Power:
            return {kColOrange, kColRed, kColRedDark, kColGold};
        case TankKind::Armor:
            if (tank.hp >= 4) {
                return {{176U, 248U, 172U, 255U}, kColGreen, kColGreenDark, kColGold};
            }
            if (tank.hp >= 2) {
                return {kColGoldLight, kColGold, kColGoldDark, kColWhite};
            }
            return {kColWhite, kColSilver, kColSilverDark, kColRed};
        default:
            return {kColWhite, kColSilver, kColSilverDark, kColWhite};
    }
}

TerrainMeshSet build_terrain_meshes(const wope::components::TilemapComponent& map) {
    TerrainMeshSet out{};
    const wope::Color white{255U, 255U, 255U, 255U};
    const wope::Color floor_a{242U, 244U, 248U, 255U};
    const wope::Color floor_b{226U, 230U, 236U, 255U};

    const auto is_water = [](wope::u16 t) noexcept {
        return static_cast<TileType>(t) == TileType::Water;
    };
    const auto is_solid_wall = [](wope::u16 t) noexcept {
        const TileType tt = static_cast<TileType>(t);
        return tt == TileType::Brick || tt == TileType::Steel;
    };
    const auto is_steel = [](wope::u16 t) noexcept {
        return static_cast<TileType>(t) == TileType::Steel;
    };

    // 1. Arena floor tiles (skipping recessed Water tiles so canals drop cleanly below y=0).
    for (wope::i32 ty = 0; ty < static_cast<wope::i32>(kGridSize); ++ty) {
        for (wope::i32 tx = 0; tx < static_cast<wope::i32>(kGridSize); ++tx) {
            const TileType tt = static_cast<TileType>(wope::tilemap3d::tile_at_safe(map, tx, ty));
            const wope::f32 cx = static_cast<wope::f32>(tx) + 0.5F;
            const wope::f32 cz = static_cast<wope::f32>(ty) + 0.5F;

            if (tt == TileType::Water) {
                wope::tilemap3d::append_recessed_tile_surface(out.water_surface, tx, ty, -0.34F,
                                                              white);
                wope::tilemap3d::append_recessed_tile_banks(out.water_banks, map, tx, ty, -0.38F,
                                                            0.0F, is_water, white);
                continue;
            }

            // Subtle 2x2 macro-tile checkerboard variation on the battlefield floor.
            const wope::Color tile_col = (((tx / 2) + (ty / 2)) % 2 == 0) ? floor_a : floor_b;
            out.floor.append_plane_xz({cx, 0.0F, cz}, {0.5F, 0.5F}, tile_col);

            if (tt == TileType::Ice) {
                out.ice.append_box({cx, 0.03F, cz}, {0.5F, 0.03F, 0.5F}, white,
                                   wope::box_face::kTopAndSides);
            } else if (tt == TileType::Brick) {
                const wope::u8 mask =
                    wope::tilemap3d::compute_wall_face_mask(map, tx, ty, is_solid_wall);
                out.bricks.append_box({cx, 0.52F, cz}, {0.5F, 0.52F, 0.5F}, white, mask);
            } else if (tt == TileType::Steel) {
                const wope::u8 mask =
                    wope::tilemap3d::compute_wall_face_mask(map, tx, ty, is_steel);

                // Steel bastion base + slightly inset beveled armor cap.
                out.steel.append_box({cx, 0.55F, cz}, {0.5F, 0.55F, 0.5F}, white, mask);
                out.steel.append_tapered_box({cx, 1.15F, cz}, {0.48F, 0.0F, 0.48F},
                                             {0.38F, 0.0F, 0.38F}, 0.06F, white,
                                             wope::box_face::kTopAndSides);
            }
        }
    }

    // 2. Subtle tactical floor markings for 3 northern enemy drop pads & 4 southern player pads.
    const wope::Color enemy_pad{154U, 66U, 58U, 255U};
    static constexpr std::array<wope::f32, 3> kEnemyPadX = {1.0F, 13.0F, 25.0F};
    for (wope::f32 px : kEnemyPadX) {
        out.spawn_pads.append_box({px, 0.015F, 1.0F}, {0.92F, 0.015F, 0.92F}, enemy_pad,
                                  wope::box_face::kPosY);
    }
    const wope::Color player_pad{112U, 132U, 96U, 255U};
    for (wope::u32 p = 0U; p < kMaxPlayers; ++p) {
        const wope::Vec2 sp = player_spawn_pos(p);
        out.spawn_pads.append_box({sim_to_world(sp.x + 8.0F), 0.015F, sim_to_world(sp.y + 8.0F)},
                                  {0.88F, 0.015F, 0.88F}, player_pad, wope::box_face::kPosY);
    }

    // 3. Outer 3D fortress perimeter walls & corner watch pylons framing the 26x26 arena.
    const wope::Color wall_col{164U, 170U, 182U, 255U};
    const wope::Color cap_col{204U, 210U, 222U, 255U};
    const wope::Color pylon_col{196U, 186U, 168U, 255U};
    const wope::f32 g = static_cast<wope::f32>(kGridSize);  // 26.0
    const wope::f32 half_g = g * 0.5F;                      // 13.0
    const wope::f32 t = 0.55F;                              // Wall half-thickness (1.1 units thick)

    // North wall (z = -t)
    out.perimeter.append_box({half_g, 0.62F, -t}, {half_g + 2.0F * t, 0.62F, t}, wall_col,
                             wope::box_face::kTopAndSides, {14.0F, 1.0F});
    out.perimeter.append_box({half_g, 1.28F, -t}, {half_g + 2.0F * t, 0.07F, t * 0.82F}, cap_col,
                             wope::box_face::kTopAndSides);
    // South wall (z = g + t, slightly lower so the perspective camera has an unobstructed view of Eagle HQ!)
    out.perimeter.append_box({half_g, 0.28F, g + t}, {half_g + 2.0F * t, 0.28F, t}, wall_col,
                             wope::box_face::kTopAndSides, {14.0F, 1.0F});
    out.perimeter.append_box({half_g, 0.60F, g + t}, {half_g + 2.0F * t, 0.06F, t * 0.82F},
                             cap_col, wope::box_face::kTopAndSides);
    // West wall (x = -t)
    out.perimeter.append_box({-t, 0.52F, half_g}, {t, 0.52F, half_g}, wall_col,
                             wope::box_face::kTopAndSides, {1.0F, 14.0F});
    out.perimeter.append_box({-t, 1.08F, half_g}, {t * 0.82F, 0.06F, half_g}, cap_col,
                             wope::box_face::kTopAndSides);
    // East wall (x = g + t)
    out.perimeter.append_box({g + t, 0.52F, half_g}, {t, 0.52F, half_g}, wall_col,
                             wope::box_face::kTopAndSides, {1.0F, 14.0F});
    out.perimeter.append_box({g + t, 1.08F, half_g}, {t * 0.82F, 0.06F, half_g}, cap_col,
                             wope::box_face::kTopAndSides);

    // Corner bastions / watch pylons.
    const std::array<wope::Vec2, 4> corners = {{
        {-t, -t},
        {g + t, -t},
        {-t, g + t},
        {g + t, g + t},
    }};
    for (const auto& c : corners) {
        const wope::f32 h = (c.y < 1.0F) ? 0.88F : 0.58F;
        out.perimeter.append_tapered_box({c.x, h, c.y}, {0.82F, 0.0F, 0.82F},
                                         {0.68F, 0.0F, 0.68F}, h, pylon_col,
                                         wope::box_face::kTopAndSides);
    }

    return out;
}

std::vector<wope::u8> build_hud_icons_rgba() {
    std::vector<wope::u8> px(static_cast<wope::usize>(kHudIconWidth) * kHudIconHeight * 4U, 0U);
    static constexpr std::array<const char*, 8> kEnemyIcon = {
        " 11  11 ", " 122221 ", " 121121 ", " 122221 ",
        " 122221 ", "  1221  ", "   11   ", "        ",
    };
    static constexpr std::array<const char*, 8> kLifeIcon = {
        "   11   ", "  1111  ", " 112211 ", " 112211 ",
        " 111111 ", " 11  11 ", " 11  11 ", "        ",
    };
    static constexpr std::array<const char*, 8> kFlagIcon = {
        " 111111 ", " 122221 ", " 12221  ", " 1111   ",
        " 1      ", " 1      ", " 1      ", "        ",
    };

    const auto draw_icon = [&](wope::u32 col, const std::array<const char*, 8>& art,
                               wope::Color c1, wope::Color c2) {
        for (wope::u32 y = 0U; y < 8U; ++y) {
            for (wope::u32 x = 0U; x < 8U; ++x) {
                const char ch = art[y][x];
                const wope::Color c = (ch == '1') ? c1 : ((ch == '2') ? c2 : kTransparent);
                const wope::usize idx = (static_cast<wope::usize>(y) * kHudIconWidth +
                                         static_cast<wope::usize>(col * 8U + x)) *
                                        4U;
                px[idx + 0U] = c.r;
                px[idx + 1U] = c.g;
                px[idx + 2U] = c.b;
                px[idx + 3U] = c.a;
            }
        }
    };
    draw_icon(0U, kEnemyIcon, kColOrange, kColRed);
    draw_icon(1U, kLifeIcon, kColGoldLight, kColGold);
    draw_icon(2U, kFlagIcon, kColWhite, kColRed);
    return px;
}

}  // namespace tank_u_3d
