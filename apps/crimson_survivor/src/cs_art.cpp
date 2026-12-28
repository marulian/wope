#include "cs_art.hpp"

#include <cmath>

#include "wope/core/rng.hpp"
#include "wope/renderer/pixel_buffer.hpp"
#include "wope/renderer/render_types.hpp"

namespace crimson_survivor {

namespace {

using wope::Color;
using wope::PixelBuffer;

constexpr Color kTransparent{0U, 0U, 0U, 0U};
constexpr Color kOutline{14U, 12U, 20U, 255U};
constexpr Color kWhite{248U, 248U, 252U, 255U};
constexpr Color kSilver{196U, 208U, 224U, 255U};
constexpr Color kSteel{114U, 126U, 146U, 255U};
constexpr Color kSteelDark{66U, 74U, 92U, 255U};
constexpr Color kCrimson{216U, 42U, 62U, 255U};
constexpr Color kCrimsonDark{128U, 22U, 38U, 255U};
constexpr Color kCrimsonBright{252U, 92U, 108U, 255U};
constexpr Color kGold{246U, 204U, 68U, 255U};
constexpr Color kGoldDark{168U, 118U, 34U, 255U};
constexpr Color kAmber{248U, 134U, 44U, 255U};
constexpr Color kCyan{84U, 212U, 252U, 255U};
constexpr Color kCyanDark{38U, 118U, 178U, 255U};
constexpr Color kBlue{58U, 136U, 238U, 255U};
constexpr Color kIndigo{44U, 48U, 96U, 255U};
constexpr Color kViolet{156U, 72U, 214U, 255U};
constexpr Color kVioletDark{84U, 36U, 128U, 255U};
constexpr Color kGreen{76U, 212U, 118U, 255U};
constexpr Color kGreenDark{36U, 112U, 64U, 255U};
constexpr Color kZombieSkin{128U, 166U, 114U, 255U};
constexpr Color kZombieDark{74U, 104U, 68U, 255U};
constexpr Color kSkin{236U, 194U, 158U, 255U};
constexpr Color kLeather{116U, 72U, 48U, 255U};
constexpr Color kBone{232U, 224U, 202U, 255U};
constexpr Color kBoneShade{166U, 156U, 136U, 255U};

void add_outline_region(PixelBuffer& buf, wope::i32 x0, wope::i32 y0, wope::i32 w, wope::i32 h,
                        Color outline_col = kOutline) {
    buf.outline_region(x0, y0, w, h, outline_col, false);
}

void draw_cobble_base(PixelBuffer& buf, wope::i32 ox, Color base, Color mortar, Color highlight,
                      wope::u32 seed) {
    buf.fill_rect(ox, 0, 16, 16, base);
    // Horizontal & staggered brick mortar seams.
    for (wope::i32 x = 0; x < 16; ++x) {
        buf.set_pixel(ox + x, 0, mortar);
        buf.set_pixel(ox + x, 8, mortar);
    }
    for (wope::i32 y = 0; y < 8; ++y) {
        buf.set_pixel(ox + 0, y, mortar);
        buf.set_pixel(ox + 8, y, mortar);
    }
    for (wope::i32 y = 8; y < 16; ++y) {
        buf.set_pixel(ox + 4, y, mortar);
        buf.set_pixel(ox + 12, y, mortar);
    }
    // Subtle stone texture speckles.
    for (wope::i32 y = 1; y < 15; ++y) {
        for (wope::i32 x = 1; x < 15; ++x) {
            if (y == 8) {
                continue;
            }
            const wope::u32 h = wope::hash_2d(static_cast<wope::u32>(x), static_cast<wope::u32>(y),
                                              seed);
            if ((h & 31U) == 0U) {
                buf.set_pixel(ox + x, y, highlight);
            } else if ((h & 31U) == 1U) {
                buf.set_pixel(ox + x, y, mortar);
            }
        }
    }
}

}  // namespace

std::vector<wope::u8> build_tileset_rgba() {
    PixelBuffer buf(kTilesetWidth, kTilesetHeight, Color{24U, 24U, 34U, 255U});

    const Color stone_base{34U, 36U, 50U, 255U};
    const Color stone_mortar{22U, 22U, 32U, 255U};
    const Color stone_hi{48U, 52U, 70U, 255U};

    // 0: Cobble
    draw_cobble_base(buf, 0 * 16, stone_base, stone_mortar, stone_hi, 11U);

    // 1: CobbleCracked
    draw_cobble_base(buf, 1 * 16, stone_base, stone_mortar, stone_hi, 29U);
    buf.draw_line({16.0F + 3.0F, 3.0F}, {16.0F + 8.0F, 7.0F}, Color{14U, 14U, 22U, 255U});
    buf.draw_line({16.0F + 8.0F, 7.0F}, {16.0F + 12.0F, 13.0F}, Color{14U, 14U, 22U, 255U});
    buf.draw_line({16.0F + 8.0F, 7.0F}, {16.0F + 5.0F, 12.0F}, Color{14U, 14U, 22U, 255U});

    // 2: CobbleMoss
    draw_cobble_base(buf, 2 * 16, stone_base, stone_mortar, stone_hi, 47U);
    const Color moss_dark{26U, 58U, 42U, 255U};
    const Color moss_mid{42U, 88U, 58U, 255U};
    buf.fill_rect(2 * 16 + 2, 1, 5, 3, moss_dark);
    buf.set_pixel(2 * 16 + 3, 2, moss_mid);
    buf.set_pixel(2 * 16 + 5, 2, moss_mid);
    buf.fill_rect(2 * 16 + 9, 9, 5, 4, moss_dark);
    buf.set_pixel(2 * 16 + 10, 10, moss_mid);
    buf.set_pixel(2 * 16 + 12, 11, moss_mid);

    // 3: GrassDark
    const wope::i32 gx = 3 * 16;
    buf.fill_rect(gx, 0, 16, 16, Color{22U, 36U, 34U, 255U});
    for (wope::i32 y = 0; y < 16; ++y) {
        for (wope::i32 x = 0; x < 16; ++x) {
            const wope::u32 h = wope::hash_2d(static_cast<wope::u32>(x), static_cast<wope::u32>(y),
                                              77U);
            if ((h % 11U) == 0U) {
                buf.set_pixel(gx + x, y, Color{34U, 58U, 48U, 255U});
            } else if ((h % 13U) == 0U) {
                buf.set_pixel(gx + x, y, Color{16U, 26U, 26U, 255U});
            }
        }
    }

    // 4: PathStone
    draw_cobble_base(buf, 4 * 16, Color{46U, 46U, 62U, 255U}, Color{28U, 28U, 40U, 255U},
                     Color{64U, 66U, 86U, 255U}, 103U);

    // 5: RitualFloor (dark stone inlaid with muted crimson occult runes)
    draw_cobble_base(buf, 5 * 16, Color{38U, 26U, 36U, 255U}, Color{22U, 14U, 22U, 255U},
                     Color{58U, 36U, 48U, 255U}, 131U);
    buf.stroke_rect(5 * 16 + 3, 3, 10, 10, Color{118U, 28U, 44U, 255U});
    buf.set_pixel(5 * 16 + 7, 7, kCrimson);
    buf.set_pixel(5 * 16 + 8, 8, kCrimson);
    buf.set_pixel(5 * 16 + 8, 7, kCrimsonDark);
    buf.set_pixel(5 * 16 + 7, 8, kCrimsonDark);

    // 6: WallFence (solid wrought-iron gothic perimeter wall)
    const wope::i32 wx = 6 * 16;
    buf.fill_rect(wx, 0, 16, 16, Color{24U, 22U, 34U, 255U});
    buf.fill_rect(wx, 10, 16, 6, Color{48U, 50U, 66U, 255U});
    buf.fill_rect(wx, 10, 16, 1, Color{78U, 82U, 104U, 255U});
    for (wope::i32 px = 2; px < 16; px += 4) {
        buf.fill_rect(wx + px, 2, 2, 9, Color{62U, 68U, 86U, 255U});
        buf.set_pixel(wx + px, 1, kSilver);
        buf.set_pixel(wx + px + 1, 2, kSteel);
    }
    buf.fill_rect(wx, 5, 16, 1, kSteel);

    // 7: StonePillar (solid carved gothic column)
    const wope::i32 px = 7 * 16;
    buf.fill_rect(px, 0, 16, 16, stone_base);
    buf.fill_rect(px + 2, 1, 12, 14, Color{62U, 66U, 86U, 255U});
    buf.fill_rect(px + 3, 2, 10, 3, Color{96U, 102U, 126U, 255U});
    buf.fill_rect(px + 4, 5, 8, 8, Color{74U, 80U, 102U, 255U});
    buf.fill_rect(px + 6, 5, 2, 8, Color{96U, 104U, 128U, 255U});
    buf.fill_rect(px + 2, 13, 12, 2, Color{42U, 44U, 58U, 255U});
    buf.stroke_rect(px + 2, 1, 12, 14, kOutline);

    // 8: Gravestone (solid carved tombstone)
    const wope::i32 tx = 8 * 16;
    buf.fill_rect(tx, 0, 16, 16, Color{24U, 34U, 34U, 255U});
    buf.fill_rect(tx + 3, 12, 10, 3, Color{34U, 28U, 28U, 255U});
    buf.fill_rect(tx + 4, 4, 8, 9, Color{88U, 94U, 114U, 255U});
    buf.fill_rect(tx + 5, 3, 6, 1, Color{114U, 122U, 144U, 255U});
    // Cross engraving on gravestone
    buf.fill_rect(tx + 7, 5, 2, 5, Color{44U, 48U, 62U, 255U});
    buf.fill_rect(tx + 6, 6, 4, 1, Color{44U, 48U, 62U, 255U});
    buf.stroke_rect(tx + 4, 4, 8, 9, kOutline);

    return buf.take_sanitized(wope::TextureAlphaMode::Opaque);
}

std::vector<wope::u8> build_hero_sheet_rgba() {
    PixelBuffer buf(kHeroSheetWidth, kHeroSheetHeight, kTransparent);

    auto draw_hero = [&](wope::i32 row, wope::i32 frame, Color cloak, Color cloak_hi, Color armor,
                         Color hat_or_helm, Color weapon_accent) {
        const wope::i32 ox = frame * 16;
        const wope::i32 oy = row * 16;
        const wope::i32 bob = frame == 1 ? 1 : 0;

        // Flowing cape behind hero
        buf.fill_rect(ox + 3, oy + 6 + bob, 4, 7 - bob, cloak);
        buf.set_pixel(ox + 2, oy + 10, cloak_hi);
        buf.set_pixel(ox + 3, oy + 7 + bob, cloak_hi);

        // Boots (stride animation)
        if (frame == 0) {
            buf.fill_rect(ox + 5, oy + 12, 2, 3, kLeather);
            buf.fill_rect(ox + 9, oy + 12, 2, 3, kLeather);
        } else {
            buf.fill_rect(ox + 4, oy + 12, 2, 3, kLeather);
            buf.fill_rect(ox + 10, oy + 11, 2, 3, kLeather);
        }

        // Torso armor
        buf.fill_rect(ox + 5, oy + 6 + bob, 6, 6, armor);
        buf.fill_rect(ox + 6, oy + 7 + bob, 4, 2, cloak_hi);  // scarf / sash
        buf.fill_rect(ox + 5, oy + 10 + bob, 6, 1, kGoldDark);  // belt

        // Head & hair/hood
        buf.fill_rect(ox + 6, oy + 3 + bob, 4, 3, kSkin);
        buf.set_pixel(ox + 9, oy + 4 + bob, kOutline);  // eye facing right
        buf.fill_rect(ox + 5, oy + 2 + bob, 6, 2, hat_or_helm);
        buf.fill_rect(ox + 6, oy + 1 + bob, 4, 1, hat_or_helm);

        // Held weapon accent on right hand
        buf.fill_rect(ox + 11, oy + 7 + bob, 2, 4, weapon_accent);
        buf.set_pixel(ox + 12, oy + 6 + bob, kWhite);

        add_outline_region(buf, ox, oy, 16, 16);
    };

    for (wope::i32 f = 0; f < 2; ++f) {
        // Row 0: Belmont (Hunter)
        draw_hero(0, f, kCrimsonDark, kCrimson, kLeather, Color{72U, 42U, 28U, 255U}, kGold);
        // Row 1: Lyra (Arcanist)
        draw_hero(1, f, kIndigo, kCyan, Color{54U, 64U, 128U, 255U}, kBlue, kCyan);
        // Row 2: Aldric (Paladin)
        draw_hero(2, f, kGreenDark, kGreen, kSteel, kSilver, kGold);
    }

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_enemy_sheet_rgba() {
    PixelBuffer buf(kEnemySheetWidth, kEnemySheetHeight, kTransparent);

    // Row 0: Shadow Bat (2 wing flap frames)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 0 * 16;
        const Color bat_body{66U, 36U, 88U, 255U};
        const Color bat_wing{98U, 48U, 132U, 255U};
        buf.fill_rect(ox + 6, oy + 6, 4, 4, bat_body);
        buf.set_pixel(ox + 6, oy + 5, bat_wing);  // ears
        buf.set_pixel(ox + 9, oy + 5, bat_wing);
        buf.set_pixel(ox + 7, oy + 7, kCrimsonBright);  // eyes
        buf.set_pixel(ox + 8, oy + 7, kCrimsonBright);
        if (f == 0) {
            // Wings up/wide
            buf.fill_rect(ox + 2, oy + 4, 4, 3, bat_wing);
            buf.fill_rect(ox + 10, oy + 4, 4, 3, bat_wing);
            buf.set_pixel(ox + 1, oy + 5, bat_body);
            buf.set_pixel(ox + 14, oy + 5, bat_body);
        } else {
            // Wings swept down
            buf.fill_rect(ox + 2, oy + 8, 4, 3, bat_wing);
            buf.fill_rect(ox + 10, oy + 8, 4, 3, bat_wing);
            buf.set_pixel(ox + 3, oy + 11, bat_body);
            buf.set_pixel(ox + 12, oy + 11, bat_body);
        }
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 1: Risen Skeleton
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 1 * 16;
        const wope::i32 bob = f;
        // Skull
        buf.fill_rect(ox + 5, oy + 2 + bob, 6, 4, kBone);
        buf.set_pixel(ox + 6, oy + 4 + bob, kOutline);
        buf.set_pixel(ox + 9, oy + 4 + bob, kOutline);
        // Ribcage
        buf.fill_rect(ox + 6, oy + 6 + bob, 4, 5, kBoneShade);
        buf.fill_rect(ox + 5, oy + 7 + bob, 6, 1, kBone);
        buf.fill_rect(ox + 5, oy + 9 + bob, 6, 1, kBone);
        // Legs
        buf.fill_rect(ox + 5 + f, oy + 11, 2, 4, kBone);
        buf.fill_rect(ox + 9 - f, oy + 11, 2, 4, kBone);
        // Rusty sword
        buf.fill_rect(ox + 12, oy + 5 + bob, 1, 5, kSilver);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 2: Zombie / Ghoul
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 2 * 16;
        const wope::i32 bob = f;
        buf.fill_rect(ox + 5, oy + 2 + bob, 6, 4, kZombieSkin);
        buf.set_pixel(ox + 6, oy + 4 + bob, kCrimsonBright);
        buf.set_pixel(ox + 9, oy + 4 + bob, kCrimsonBright);
        buf.fill_rect(ox + 4, oy + 6 + bob, 8, 6, kVioletDark);
        buf.fill_rect(ox + 5, oy + 7 + bob, 6, 2, kZombieDark);
        // Outstretched arms
        buf.fill_rect(ox + 11, oy + 6 + bob, 3, 2, kZombieSkin);
        buf.fill_rect(ox + 5, oy + 12, 2, 3 - bob, kZombieDark);
        buf.fill_rect(ox + 9, oy + 11 + bob, 2, 3, kZombieDark);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 3: Crimson Ghost (dithered ethereal cutout silhouette)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 3 * 16;
        const Color ghost_core{198U, 214U, 238U, 255U};
        const Color ghost_edge{122U, 152U, 204U, 255U};
        buf.fill_circle(ox + 8, oy + 6 + f, 4, ghost_core);
        for (wope::i32 y = 7; y <= 13; ++y) {
            for (wope::i32 x = 4; x <= 11; ++x) {
                if (((x + y + f) & 1) == 0) {
                    buf.set_pixel(ox + x, oy + y, y < 11 ? ghost_core : ghost_edge);
                }
            }
        }
        buf.set_pixel(ox + 6, oy + 6 + f, kCrimsonBright);
        buf.set_pixel(ox + 9, oy + 6 + f, kCrimsonBright);
        add_outline_region(buf, ox, oy, 16, 16, Color{36U, 46U, 72U, 255U});
    }

    // Row 4: Bone Cultist (ranged mage)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 4 * 16;
        const wope::i32 bob = f;
        // Hooded crimson robe
        buf.fill_rect(ox + 5, oy + 2 + bob, 6, 4, kCrimsonDark);
        buf.fill_rect(ox + 6, oy + 4 + bob, 4, 2, kOutline);
        buf.set_pixel(ox + 7, oy + 4 + bob, kGold);
        buf.set_pixel(ox + 9, oy + 4 + bob, kGold);
        buf.fill_rect(ox + 4, oy + 6 + bob, 8, 8 - bob, kCrimsonDark);
        buf.fill_rect(ox + 7, oy + 6 + bob, 2, 8 - bob, kGoldDark);
        // Glowing staff
        buf.fill_rect(ox + 12, oy + 3, 1, 11, kLeather);
        buf.fill_rect(ox + 11, oy + 2 + f, 3, 2, kCrimsonBright);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 5: Armored Knight (heavy elite)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 5 * 16;
        const wope::i32 bob = f;
        // Plume & Greathelm
        buf.fill_rect(ox + 6, oy + 1 + bob, 4, 2, kCrimson);
        buf.fill_rect(ox + 4, oy + 3 + bob, 8, 4, kSilver);
        buf.fill_rect(ox + 5, oy + 5 + bob, 6, 1, kOutline);  // visor slit
        buf.set_pixel(ox + 7, oy + 5 + bob, kCrimsonBright);
        // Heavy plate torso & tower shield
        buf.fill_rect(ox + 3, oy + 7 + bob, 10, 5, kSteel);
        buf.fill_rect(ox + 2, oy + 6 + bob, 4, 7, kSteelDark);
        buf.fill_rect(ox + 3, oy + 7 + bob, 2, 5, kGold);
        // Greaves
        buf.fill_rect(ox + 4 + f, oy + 12, 3, 3, kSteelDark);
        buf.fill_rect(ox + 9 - f, oy + 12, 3, 3, kSteelDark);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 6: Feral Werewolf (fast weaving stalker)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 6 * 16;
        const Color fur_dark{74U, 72U, 88U, 255U};
        const Color fur_mid{122U, 120U, 138U, 255U};
        const Color fur_light{172U, 170U, 188U, 255U};
        const wope::i32 bob = f;
        // Pointed wolf ears & snarling snout
        buf.fill_rect(ox + 4, oy + 1 + bob, 2, 3, fur_dark);
        buf.fill_rect(ox + 9, oy + 1 + bob, 2, 3, fur_dark);
        buf.fill_rect(ox + 4, oy + 3 + bob, 7, 4, fur_mid);
        buf.fill_rect(ox + 9, oy + 5 + bob, 4, 2, fur_light);  // snout
        buf.set_pixel(ox + 6, oy + 4 + bob, kGold);            // amber eye
        buf.set_pixel(ox + 9, oy + 4 + bob, kGold);
        buf.set_pixel(ox + 11, oy + 6 + bob, kWhite);          // fang
        buf.set_pixel(ox + 12, oy + 6 + bob, kCrimsonBright);  // jaw
        // Hunched shaggy torso & mane
        buf.fill_rect(ox + 3, oy + 7 + bob, 8, 5, fur_dark);
        buf.fill_rect(ox + 5, oy + 7 + bob, 5, 3, fur_mid);
        buf.fill_rect(ox + 2, oy + 8 + bob, 2, 3, fur_light);  // bushy tail
        // Bounding clawed legs
        buf.fill_rect(ox + 4 - f, oy + 12, 2, 3, fur_mid);
        buf.fill_rect(ox + 9 + f, oy + 11 + bob, 3, 3, fur_light);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 7: Bloat Fiend (volatile acid detonator)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 7 * 16;
        const Color bloat_dark{54U, 96U, 52U, 255U};
        const Color bloat_mid{86U, 148U, 72U, 255U};
        const Color acid_glow = (f == 0) ? Color{168U, 242U, 92U, 255U}
                                         : Color{220U, 255U, 132U, 255U};
        const Color pustule_vio{156U, 76U, 164U, 255U};
        // Swollen bulbous body (expands slightly on frame 1)
        buf.fill_circle(ox + 8, oy + 8, 5 + f, bloat_dark);
        buf.fill_circle(ox + 8, oy + 8, 4, bloat_mid);
        // Glowing toxic pustules
        buf.fill_rect(ox + 4, oy + 5 + f, 2, 2, acid_glow);
        buf.fill_rect(ox + 10, oy + 6 - f, 2, 2, acid_glow);
        buf.fill_rect(ox + 6, oy + 10, 3, 2, pustule_vio);
        buf.set_pixel(ox + 7, oy + 10, acid_glow);
        // Sunken head & glowing eyes
        buf.fill_rect(ox + 6, oy + 3, 4, 3, bloat_mid);
        buf.set_pixel(ox + 6, oy + 4, kGold);
        buf.set_pixel(ox + 9, oy + 4, kGold);
        // Stubby legs
        buf.fill_rect(ox + 5, oy + 13, 2, 2, bloat_dark);
        buf.fill_rect(ox + 9, oy + 13, 2, 2, bloat_dark);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 8: Stone Gargoyle (flying swoop tank)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 8 * 16;
        const Color stone_dark{66U, 70U, 82U, 255U};
        const Color stone_mid{108U, 114U, 130U, 255U};
        const Color stone_hi{156U, 162U, 178U, 255U};
        // Flapping stone bat-wings
        if (f == 0) {
            buf.fill_rect(ox + 1, oy + 3, 4, 6, stone_dark);
            buf.fill_rect(ox + 11, oy + 3, 4, 6, stone_dark);
            buf.fill_rect(ox + 2, oy + 4, 2, 4, stone_mid);
            buf.fill_rect(ox + 12, oy + 4, 2, 4, stone_mid);
        } else {
            buf.fill_rect(ox + 1, oy + 6, 4, 6, stone_dark);
            buf.fill_rect(ox + 11, oy + 6, 4, 6, stone_dark);
            buf.fill_rect(ox + 2, oy + 7, 2, 4, stone_mid);
            buf.fill_rect(ox + 12, oy + 7, 2, 4, stone_mid);
        }
        // Horned head
        buf.set_pixel(ox + 5, oy + 1, stone_hi);
        buf.set_pixel(ox + 10, oy + 1, stone_hi);
        buf.fill_rect(ox + 5, oy + 2, 6, 4, stone_mid);
        buf.fill_rect(ox + 6, oy + 2, 4, 1, stone_hi);
        buf.set_pixel(ox + 6, oy + 4, kCrimsonBright);
        buf.set_pixel(ox + 9, oy + 4, kCrimsonBright);
        // Sculpted stone torso & clawed feet
        buf.fill_rect(ox + 5, oy + 6, 6, 6, stone_mid);
        buf.fill_rect(ox + 6, oy + 7, 4, 3, stone_hi);
        buf.fill_rect(ox + 5, oy + 12, 2, 3, stone_dark);
        buf.fill_rect(ox + 9, oy + 12, 2, 3, stone_dark);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 9: Necromancer (bone summoner)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 9 * 16;
        const wope::i32 bob = f;
        const Color robe_dark{42U, 24U, 66U, 255U};
        const Color robe_mid{78U, 44U, 118U, 255U};
        // Hood & skull visage
        buf.fill_rect(ox + 4, oy + 1 + bob, 8, 5, robe_dark);
        buf.fill_rect(ox + 5, oy + 2 + bob, 6, 4, kBone);
        buf.set_pixel(ox + 6, oy + 4 + bob, kCyan);
        buf.set_pixel(ox + 9, oy + 4 + bob, kCyan);
        // Tall lich mantle with cyan rune trim
        buf.fill_rect(ox + 4, oy + 6 + bob, 8, 9 - bob, robe_dark);
        buf.fill_rect(ox + 5, oy + 7 + bob, 6, 7 - bob, robe_mid);
        buf.fill_rect(ox + 7, oy + 7 + bob, 2, 6 - bob, kCyanDark);
        buf.set_pixel(ox + 7, oy + 8 + bob, kCyan);
        buf.set_pixel(ox + 8, oy + 10 + bob, kCyan);
        // Skull-topped necromantic staff
        buf.fill_rect(ox + 13, oy + 3, 1, 12, kBoneShade);
        buf.fill_rect(ox + 12, oy + 1 + f, 3, 3, kBone);
        buf.set_pixel(ox + 13, oy + 2 + f, kCyan);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 10: Vampire Spawn (crimson shadow-blink duelist)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 10 * 16;
        const wope::i32 bob = f;
        const Color vamp_skin{222U, 214U, 232U, 255U};
        const Color cloak_blk{28U, 22U, 36U, 255U};
        // High upturned aristocratic collar & slicked hair
        buf.fill_rect(ox + 3, oy + 2 + bob, 10, 5, cloak_blk);
        buf.fill_rect(ox + 4, oy + 3 + bob, 8, 3, kCrimson);
        buf.fill_rect(ox + 5, oy + 2 + bob, 6, 4, vamp_skin);
        buf.fill_rect(ox + 5, oy + 1 + bob, 6, 2, cloak_blk);
        buf.set_pixel(ox + 6, oy + 4 + bob, kCrimsonBright);
        buf.set_pixel(ox + 9, oy + 4 + bob, kCrimsonBright);
        buf.set_pixel(ox + 7, oy + 5 + bob, kWhite);  // fangs
        buf.set_pixel(ox + 8, oy + 5 + bob, kWhite);
        // Billowing black & crimson cape
        buf.fill_rect(ox + 3 - f, oy + 7 + bob, 10 + f * 2, 7 - bob, cloak_blk);
        buf.fill_rect(ox + 5, oy + 7 + bob, 6, 6 - bob, kCrimsonDark);
        buf.fill_rect(ox + 7, oy + 7 + bob, 2, 5 - bob, kCrimsonBright);
        buf.fill_rect(ox + 5, oy + 13, 2, 2, cloak_blk);
        buf.fill_rect(ox + 9, oy + 13, 2, 2, cloak_blk);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 11: Infernal Skull (flaming spiral orbiter)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 16;
        const wope::i32 oy = 11 * 16;
        const Color flame_red{228U, 54U, 36U, 255U};
        const Color flame_org{250U, 134U, 38U, 255U};
        const Color flame_yel{255U, 224U, 88U, 255U};
        // Flickering fire crown & aura
        buf.fill_circle(ox + 8, oy + 8, 5, flame_red);
        buf.fill_rect(ox + 5 + f, oy + 1, 2, 4, flame_org);
        buf.fill_rect(ox + 7, oy + 1 + (1 - f), 2, 4, flame_yel);
        buf.fill_rect(ox + 9 - f, oy + 2, 2, 3, flame_org);
        buf.fill_rect(ox + 3, oy + 5 + f, 2, 4, flame_org);
        buf.fill_rect(ox + 11, oy + 6 - f, 2, 4, flame_org);
        // Glowing bone skull center
        buf.fill_rect(ox + 5, oy + 5, 6, 6, kBone);
        buf.fill_rect(ox + 6, oy + 11, 4, 2, kBoneShade);
        buf.set_pixel(ox + 6, oy + 7, kOutline);
        buf.set_pixel(ox + 9, oy + 7, kOutline);
        buf.set_pixel(ox + 6, oy + 8, flame_yel);
        buf.set_pixel(ox + 9, oy + 8, flame_yel);
        buf.set_pixel(ox + 7, oy + 11, kOutline);
        buf.set_pixel(ox + 8, oy + 11, kOutline);
        add_outline_region(buf, ox, oy, 16, 16, Color{48U, 14U, 16U, 255U});
    }

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_boss_sheet_rgba() {
    PixelBuffer buf(kBossSheetWidth, kBossSheetHeight, kTransparent);

    // Row 0: Mini-Boss — Blood Warden (24x24 silhouette inside 32x32 cell)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 32;
        const wope::i32 oy = 0;
        const wope::i32 bob = f == 1 ? 1 : 0;

        // Tattered crimson reaper cloak
        buf.fill_rect(ox + 8, oy + 11 + bob, 16, 15 - bob, kCrimsonDark);
        buf.fill_rect(ox + 10, oy + 12 + bob, 12, 12 - bob, Color{78U, 18U, 34U, 255U});
        // Bone pauldrons
        buf.fill_rect(ox + 6, oy + 10 + bob, 5, 4, kBone);
        buf.fill_rect(ox + 21, oy + 10 + bob, 5, 4, kBone);
        // Hood & glowing eyes
        buf.fill_rect(ox + 11, oy + 4 + bob, 10, 7, kCrimsonDark);
        buf.fill_rect(ox + 12, oy + 6 + bob, 8, 4, kOutline);
        buf.fill_rect(ox + 13, oy + 7 + bob, 2, 2, kGold);
        buf.fill_rect(ox + 17, oy + 7 + bob, 2, 2, kGold);
        // Massive reaper scythe
        buf.fill_rect(ox + 25, oy + 4 + bob, 2, 22 - bob, kSteelDark);
        buf.fill_rect(ox + 19, oy + 3 + bob, 8, 3, kSilver);
        buf.fill_rect(ox + 17, oy + 5 + bob, 4, 2, kCrimsonBright);

        add_outline_region(buf, ox, oy, 32, 32);
    }

    // Row 1: Final Boss — Lord Malakor, The Crimson Sovereign (full 32x32)
    for (wope::i32 f = 0; f < 2; ++f) {
        const wope::i32 ox = f * 32;
        const wope::i32 oy = 32;
        const wope::i32 bob = f == 1 ? 1 : 0;

        // Billowing bat-like sovereign wings
        const Color wing_dark{58U, 14U, 34U, 255U};
        const Color wing_mid{112U, 24U, 48U, 255U};
        buf.fill_rect(ox + 1, oy + 8 - bob, 8, 13, wing_dark);
        buf.fill_rect(ox + 23, oy + 8 - bob, 8, 13, wing_dark);
        buf.fill_rect(ox + 3, oy + 9 - bob, 5, 9, wing_mid);
        buf.fill_rect(ox + 24, oy + 9 - bob, 5, 9, wing_mid);
        // Wing spikes
        buf.fill_rect(ox + 1, oy + 5 - bob, 2, 4, kCrimson);
        buf.fill_rect(ox + 29, oy + 5 - bob, 2, 4, kCrimson);

        // Regal mantle & armored obsidian torso
        buf.fill_rect(ox + 8, oy + 12 + bob, 16, 16 - bob, Color{34U, 22U, 42U, 255U});
        buf.fill_rect(ox + 10, oy + 13 + bob, 12, 13 - bob, kCrimsonDark);
        // Crimson chest core sigil
        buf.fill_rect(ox + 14, oy + 15 + bob, 4, 5, kCrimsonBright);
        buf.fill_rect(ox + 15, oy + 16 + bob, 2, 3, kGold);
        // Gold shoulder armor
        buf.fill_rect(ox + 7, oy + 11 + bob, 5, 4, kGold);
        buf.fill_rect(ox + 20, oy + 11 + bob, 5, 4, kGold);

        // Pale vampire face & blazing eyes
        buf.fill_rect(ox + 12, oy + 6 + bob, 8, 6, Color{216U, 206U, 226U, 255U});
        buf.fill_rect(ox + 13, oy + 8 + bob, 2, 2, kCrimsonBright);
        buf.fill_rect(ox + 17, oy + 8 + bob, 2, 2, kCrimsonBright);
        // Golden horned crown
        buf.fill_rect(ox + 11, oy + 4 + bob, 10, 3, kGold);
        buf.fill_rect(ox + 11, oy + 2 + bob, 2, 3, kGold);
        buf.fill_rect(ox + 15, oy + 1 + bob, 2, 4, kCrimsonBright);
        buf.fill_rect(ox + 19, oy + 2 + bob, 2, 3, kGold);

        add_outline_region(buf, ox, oy, 32, 32);
    }

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_props_sheet_rgba() {
    PixelBuffer buf(kPropSheetWidth, kPropSheetHeight, kTransparent);

    auto cell_origin = [](wope::u32 idx) -> std::pair<wope::i32, wope::i32> {
        return {static_cast<wope::i32>((idx % kPropSheetCols) * kPropSpriteSize),
                static_cast<wope::i32>((idx / kPropSheetCols) * kPropSpriteSize)};
    };

    // 0: Magic Bolt
    {
        auto [ox, oy] = cell_origin(prop_index::kMagicBolt);
        buf.fill_circle(ox + 8, oy + 8, 3, kCyan);
        buf.fill_rect(ox + 7, oy + 7, 3, 3, kWhite);
        buf.set_pixel(ox + 4, oy + 8, kCyanDark);
        add_outline_region(buf, ox, oy, 16, 16, Color{20U, 52U, 96U, 255U});
    }

    // 1: Holy Wand Bolt (evolved)
    {
        auto [ox, oy] = cell_origin(prop_index::kHolyBolt);
        buf.fill_circle(ox + 8, oy + 8, 4, kGold);
        buf.fill_circle(ox + 8, oy + 8, 2, kWhite);
        buf.fill_rect(ox + 3, oy + 7, 11, 2, kCyan);
        buf.fill_rect(ox + 7, oy + 3, 2, 11, kCyan);
        add_outline_region(buf, ox, oy, 16, 16, kOutline);
    }

    // 2: Silver Knife
    {
        auto [ox, oy] = cell_origin(prop_index::kSilverKnife);
        buf.fill_rect(ox + 3, oy + 7, 3, 2, kLeather);
        buf.fill_rect(ox + 6, oy + 6, 1, 4, kGold);
        buf.fill_rect(ox + 7, oy + 7, 6, 2, kSilver);
        buf.set_pixel(ox + 13, oy + 7, kWhite);
        buf.set_pixel(ox + 12, oy + 7, kWhite);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 3: Thousand Edge (evolved)
    {
        auto [ox, oy] = cell_origin(prop_index::kThousandEdge);
        buf.fill_rect(ox + 2, oy + 7, 3, 2, kCrimson);
        buf.fill_rect(ox + 5, oy + 5, 2, 6, kGold);
        buf.fill_rect(ox + 7, oy + 6, 7, 4, kWhite);
        buf.fill_rect(ox + 7, oy + 8, 6, 1, kCyan);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 4: Orbital Grimoire
    {
        auto [ox, oy] = cell_origin(prop_index::kGrimoire);
        buf.fill_rect(ox + 4, oy + 3, 8, 10, kBlue);
        buf.fill_rect(ox + 5, oy + 4, 6, 8, kIndigo);
        buf.fill_rect(ox + 4, oy + 3, 2, 10, kGold);
        buf.fill_rect(ox + 7, oy + 6, 3, 4, kCyan);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 5: Unholy Vespers (evolved grimoire)
    {
        auto [ox, oy] = cell_origin(prop_index::kUnholyVespers);
        buf.fill_rect(ox + 3, oy + 2, 10, 12, kCrimson);
        buf.fill_rect(ox + 5, oy + 4, 6, 8, kCrimsonDark);
        buf.fill_rect(ox + 3, oy + 2, 2, 12, kGold);
        buf.fill_rect(ox + 7, oy + 6, 3, 4, kGold);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 6: Enemy Cultist Orb
    {
        auto [ox, oy] = cell_origin(prop_index::kEnemyOrb);
        buf.fill_circle(ox + 8, oy + 8, 3, kCrimson);
        buf.fill_rect(ox + 7, oy + 7, 2, 2, kGold);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 7: Boss Blood Orb
    {
        auto [ox, oy] = cell_origin(prop_index::kBossOrb);
        buf.fill_circle(ox + 8, oy + 8, 4, kCrimsonDark);
        buf.fill_circle(ox + 8, oy + 8, 3, kCrimsonBright);
        buf.fill_rect(ox + 7, oy + 7, 2, 2, kWhite);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 8, 9, 10: XP Gems (Blue, Green, Red)
    auto draw_gem = [&](wope::u32 idx, Color dark_col, Color main_col, Color hi_col,
                        wope::i32 half_h) {
        auto [ox, oy] = cell_origin(idx);
        for (wope::i32 dy = -half_h; dy <= half_h; ++dy) {
            const wope::i32 span = half_h - std::abs(dy);
            for (wope::i32 dx = -span; dx <= span; ++dx) {
                Color col = main_col;
                if (dx < 0 && dy < 0) {
                    col = hi_col;
                } else if (dx > 0 && dy > 0) {
                    col = dark_col;
                }
                buf.set_pixel(ox + 8 + dx, oy + 8 + dy, col);
            }
        }
        buf.set_pixel(ox + 7, oy + 7, kWhite);
        add_outline_region(buf, ox, oy, 16, 16);
    };
    draw_gem(prop_index::kGemBlue, kCyanDark, kBlue, kCyan, 3);
    draw_gem(prop_index::kGemGreen, kGreenDark, kGreen, Color{180U, 252U, 194U, 255U}, 4);
    draw_gem(prop_index::kGemRed, kCrimsonDark, kCrimson, kGold, 5);

    // 11: Roast Chicken (heal)
    {
        auto [ox, oy] = cell_origin(prop_index::kChicken);
        buf.fill_rect(ox + 3, oy + 10, 10, 2, kSilver);  // plate
        buf.fill_circle(ox + 7, oy + 8, 3, Color{198U, 114U, 46U, 255U});
        buf.fill_rect(ox + 6, oy + 6, 3, 2, kAmber);
        buf.fill_rect(ox + 10, oy + 8, 3, 2, kBone);  // bone
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 12: Magnet Orb
    {
        auto [ox, oy] = cell_origin(prop_index::kMagnet);
        buf.fill_rect(ox + 4, oy + 5, 2, 6, kBlue);
        buf.fill_rect(ox + 10, oy + 5, 2, 6, kCrimson);
        buf.fill_rect(ox + 4, oy + 10, 8, 2, kSteel);
        buf.fill_rect(ox + 4, oy + 4, 2, 2, kSilver);
        buf.fill_rect(ox + 10, oy + 4, 2, 2, kSilver);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 13: Holy Rosary (nuke)
    {
        auto [ox, oy] = cell_origin(prop_index::kRosary);
        buf.fill_rect(ox + 7, oy + 3, 2, 10, kGold);
        buf.fill_rect(ox + 4, oy + 5, 8, 2, kGold);
        buf.set_pixel(ox + 7, oy + 5, kWhite);
        buf.set_pixel(ox + 8, oy + 6, kCyan);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 14: Treasure Chest (mini-boss reward)
    {
        auto [ox, oy] = cell_origin(prop_index::kChest);
        buf.fill_rect(ox + 3, oy + 5, 10, 7, kCrimsonDark);
        buf.fill_rect(ox + 3, oy + 4, 10, 2, kGold);
        buf.fill_rect(ox + 3, oy + 8, 10, 1, kGold);
        buf.fill_rect(ox + 7, oy + 7, 2, 3, kWhite);  // clasp
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 15: Torch Brazier (legacy intact slot)
    {
        auto [ox, oy] = cell_origin(prop_index::kTorch);
        buf.fill_rect(ox + 6, oy + 9, 4, 5, kSteelDark);
        buf.fill_rect(ox + 5, oy + 8, 6, 2, kSteel);
        buf.fill_circle(ox + 8, oy + 6, 3, kAmber);
        buf.fill_rect(ox + 7, oy + 4, 2, 3, kGold);
        buf.set_pixel(ox + 8, oy + 3, kWhite);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    const Color wood_dark{74U, 44U, 26U, 255U};
    const Color wood_mid{122U, 76U, 44U, 255U};
    const Color wood_hi{166U, 112U, 66U, 255U};
    const Color barrel_dark{54U, 28U, 30U, 255U};
    const Color barrel_mid{96U, 46U, 44U, 255U};
    const Color stone_dark{54U, 58U, 74U, 255U};
    const Color stone_mid{96U, 102U, 122U, 255U};
    const Color stone_hi{144U, 152U, 174U, 255U};
    const Color ash_dark{36U, 34U, 44U, 255U};
    const Color ash_mid{68U, 66U, 78U, 255U};

    // Row 2 (16..19): WoodenCrate [Intact, Cracked, Breaking, Rubble]
    {
        // 16: Intact iron-bound gothic oak crate
        auto [ox, oy] = cell_origin(prop_index::kCrateBase + 0U);
        buf.fill_rect(ox + 3, oy + 3, 10, 11, wood_mid);
        buf.fill_rect(ox + 3, oy + 3, 10, 2, wood_hi);
        buf.fill_rect(ox + 3, oy + 12, 10, 2, wood_dark);
        // Horizontal plank seams & diagonal brace
        buf.fill_rect(ox + 4, oy + 7, 8, 1, wood_dark);
        buf.fill_rect(ox + 4, oy + 10, 8, 1, wood_dark);
        buf.draw_line({static_cast<wope::f32>(ox + 4), static_cast<wope::f32>(oy + 4)},
                      {static_cast<wope::f32>(ox + 11), static_cast<wope::f32>(oy + 11)}, wood_hi);
        // Iron corner straps & rivets
        buf.fill_rect(ox + 3, oy + 3, 2, 11, kSteelDark);
        buf.fill_rect(ox + 11, oy + 3, 2, 11, kSteelDark);
        buf.set_pixel(ox + 3, oy + 4, kSilver);
        buf.set_pixel(ox + 12, oy + 4, kSilver);
        buf.set_pixel(ox + 3, oy + 12, kSilver);
        buf.set_pixel(ox + 12, oy + 12, kSilver);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 17: Cracked oak crate (split corner + dark fissure)
        auto [ox, oy] = cell_origin(prop_index::kCrateBase + 1U);
        buf.fill_rect(ox + 3, oy + 4, 10, 10, wood_mid);
        buf.fill_rect(ox + 3, oy + 4, 7, 2, wood_hi);
        buf.fill_rect(ox + 3, oy + 12, 10, 2, wood_dark);
        buf.fill_rect(ox + 3, oy + 4, 2, 10, kSteelDark);
        buf.fill_rect(ox + 11, oy + 5, 2, 9, kSteelDark);
        // Jagged crack across face + missing top-right chip
        buf.fill_rect(ox + 10, oy + 3, 2, 2, wood_hi);
        buf.draw_line({static_cast<wope::f32>(ox + 10), static_cast<wope::f32>(oy + 4)},
                      {static_cast<wope::f32>(ox + 6), static_cast<wope::f32>(oy + 9)}, kOutline);
        buf.draw_line({static_cast<wope::f32>(ox + 6), static_cast<wope::f32>(oy + 9)},
                      {static_cast<wope::f32>(ox + 9), static_cast<wope::f32>(oy + 12)}, kOutline);
        buf.set_pixel(ox + 7, oy + 7, wood_dark);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 18: Shattering crate mid-collapse (flying splinters & split walls)
        auto [ox, oy] = cell_origin(prop_index::kCrateBase + 2U);
        buf.fill_rect(ox + 2, oy + 8, 5, 6, wood_mid);
        buf.fill_rect(ox + 2, oy + 8, 2, 6, kSteelDark);
        buf.fill_rect(ox + 9, oy + 7, 5, 7, wood_dark);
        buf.fill_rect(ox + 10, oy + 8, 3, 4, wood_mid);
        // Flying top plank & wood splinters
        buf.fill_rect(ox + 4, oy + 3, 6, 2, wood_hi);
        buf.fill_rect(ox + 11, oy + 4, 3, 2, wood_hi);
        buf.fill_rect(ox + 6, oy + 6, 2, 3, wood_hi);
        buf.set_pixel(ox + 3, oy + 5, wood_hi);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 19: Crate rubble heap
        auto [ox, oy] = cell_origin(prop_index::kCrateBase + 3U);
        buf.fill_rect(ox + 2, oy + 11, 12, 3, wood_dark);
        buf.fill_rect(ox + 3, oy + 10, 6, 2, wood_mid);
        buf.fill_rect(ox + 8, oy + 9, 4, 2, wood_hi);
        buf.fill_rect(ox + 5, oy + 12, 3, 1, kSteel);
        buf.set_pixel(ox + 11, oy + 12, kSilver);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 2 (20..23): CursedBarrel [Intact, Cracked/Primed, Bursting, Scorched Rubble]
    {
        // 20: Intact cursed explosive barrel with crimson alchemy sigil
        auto [ox, oy] = cell_origin(prop_index::kBarrelBase + 0U);
        buf.fill_rect(ox + 4, oy + 3, 8, 11, barrel_mid);
        buf.fill_rect(ox + 3, oy + 5, 10, 7, barrel_mid);
        buf.fill_rect(ox + 4, oy + 3, 8, 2, barrel_dark);
        buf.fill_rect(ox + 11, oy + 5, 2, 7, barrel_dark);
        // Iron hoops
        buf.fill_rect(ox + 3, oy + 5, 10, 2, kSteelDark);
        buf.fill_rect(ox + 3, oy + 10, 10, 2, kSteelDark);
        buf.fill_rect(ox + 4, oy + 5, 3, 1, kSilver);
        buf.fill_rect(ox + 4, oy + 10, 3, 1, kSilver);
        // Glowing crimson hazard rune
        buf.fill_rect(ox + 7, oy + 7, 2, 3, kCrimsonBright);
        buf.set_pixel(ox + 6, oy + 8, kCrimson);
        buf.set_pixel(ox + 9, oy + 8, kCrimson);
        buf.set_pixel(ox + 7, oy + 8, kGold);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 21: Cracked / Primed cursed barrel leaking fiery magma glow
        auto [ox, oy] = cell_origin(prop_index::kBarrelBase + 1U);
        buf.fill_rect(ox + 4, oy + 3, 8, 11, barrel_mid);
        buf.fill_rect(ox + 3, oy + 5, 10, 7, barrel_mid);
        buf.fill_rect(ox + 3, oy + 5, 10, 2, kSteelDark);
        buf.fill_rect(ox + 3, oy + 10, 10, 2, kSteelDark);
        // Glowing volatile fissures bursting through staves
        buf.draw_line({static_cast<wope::f32>(ox + 5), static_cast<wope::f32>(oy + 4)},
                      {static_cast<wope::f32>(ox + 10), static_cast<wope::f32>(oy + 12)},
                      kCrimsonBright);
        buf.fill_rect(ox + 7, oy + 7, 3, 3, kAmber);
        buf.set_pixel(ox + 8, oy + 8, kWhite);
        buf.set_pixel(ox + 6, oy + 3, kGold);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 22: Bursting barrel mid-explosion (staves blowing outward + fiery core)
        auto [ox, oy] = cell_origin(prop_index::kBarrelBase + 2U);
        buf.fill_circle(ox + 8, oy + 8, 5, kCrimson);
        buf.fill_circle(ox + 8, oy + 8, 3, kAmber);
        buf.fill_rect(ox + 7, oy + 7, 3, 3, kWhite);
        // Blown-out charred staves
        buf.fill_rect(ox + 2, oy + 4, 2, 5, barrel_dark);
        buf.fill_rect(ox + 12, oy + 4, 2, 5, barrel_dark);
        buf.fill_rect(ox + 3, oy + 11, 3, 2, kSteel);
        buf.fill_rect(ox + 10, oy + 11, 3, 2, kSteel);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 23: Scorched smoldering barrel staves & glowing embers
        auto [ox, oy] = cell_origin(prop_index::kBarrelBase + 3U);
        buf.fill_rect(ox + 2, oy + 10, 12, 4, ash_dark);
        buf.fill_rect(ox + 3, oy + 11, 4, 2, barrel_dark);
        buf.fill_rect(ox + 9, oy + 10, 4, 2, barrel_dark);
        buf.fill_rect(ox + 5, oy + 12, 6, 1, kSteelDark);
        // Glowing red-orange coals
        buf.set_pixel(ox + 6, oy + 11, kCrimsonBright);
        buf.set_pixel(ox + 8, oy + 11, kAmber);
        buf.set_pixel(ox + 9, oy + 12, kGold);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 3 (24..27): BoneUrn [Intact, Cracked, Shattering, Rubble]
    {
        // 24: Intact gothic ossuary bone urn
        auto [ox, oy] = cell_origin(prop_index::kUrnBase + 0U);
        buf.fill_rect(ox + 5, oy + 3, 6, 2, kBone);        // rim
        buf.fill_rect(ox + 6, oy + 5, 4, 2, kBoneShade);   // neck
        buf.fill_circle(ox + 8, oy + 9, 4, kBone);         // belly
        buf.fill_rect(ox + 9, oy + 7, 3, 5, kBoneShade);   // right shade
        buf.fill_rect(ox + 5, oy + 13, 6, 1, kSteelDark);  // pedestal base
        buf.fill_rect(ox + 5, oy + 8, 6, 1, kViolet);      // occult trim band
        buf.set_pixel(ox + 7, oy + 10, kOutline);          // tiny skull eyes
        buf.set_pixel(ox + 9, oy + 10, kOutline);
        buf.set_pixel(ox + 6, oy + 7, kWhite);             // porcelain glint
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 25: Cracked ossuary urn with violet spectral glow
        auto [ox, oy] = cell_origin(prop_index::kUrnBase + 1U);
        buf.fill_rect(ox + 5, oy + 3, 5, 2, kBone);
        buf.fill_rect(ox + 6, oy + 5, 4, 2, kBoneShade);
        buf.fill_circle(ox + 8, oy + 9, 4, kBone);
        buf.fill_rect(ox + 9, oy + 7, 3, 5, kBoneShade);
        buf.fill_rect(ox + 5, oy + 13, 6, 1, kSteelDark);
        // Jagged crack + glowing spectral core
        buf.draw_line({static_cast<wope::f32>(ox + 9), static_cast<wope::f32>(oy + 4)},
                      {static_cast<wope::f32>(ox + 6), static_cast<wope::f32>(oy + 11)}, kViolet);
        buf.set_pixel(ox + 8, oy + 8, kCyan);
        buf.set_pixel(ox + 7, oy + 9, kWhite);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 26: Shattering urn (flying ceramic halves + spectral flash)
        auto [ox, oy] = cell_origin(prop_index::kUrnBase + 2U);
        buf.fill_rect(ox + 2, oy + 6, 4, 6, kBone);
        buf.fill_rect(ox + 10, oy + 5, 4, 6, kBoneShade);
        buf.fill_rect(ox + 6, oy + 7, 4, 4, kViolet);
        buf.fill_rect(ox + 7, oy + 8, 2, 2, kCyan);
        buf.fill_rect(ox + 5, oy + 3, 3, 2, kBone);
        buf.fill_rect(ox + 5, oy + 12, 6, 2, kBoneShade);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 27: Urn shards & scattered bones
        auto [ox, oy] = cell_origin(prop_index::kUrnBase + 3U);
        buf.fill_rect(ox + 3, oy + 11, 4, 3, kBoneShade);
        buf.fill_rect(ox + 8, oy + 10, 5, 3, kBone);
        buf.fill_rect(ox + 6, oy + 12, 3, 2, kVioletDark);
        buf.set_pixel(ox + 4, oy + 11, kWhite);
        buf.set_pixel(ox + 10, oy + 11, kBoneShade);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 3 (28..31): CrackedGravestone [Intact, Cracked, Crumbling, Rubble]
    {
        // 28: Intact weathered gothic gravestone (destructible variant with hairline fracture)
        auto [ox, oy] = cell_origin(prop_index::kGravestoneBase + 0U);
        buf.fill_rect(ox + 4, oy + 4, 8, 10, stone_mid);
        buf.fill_rect(ox + 5, oy + 3, 6, 2, stone_hi);
        buf.fill_rect(ox + 10, oy + 4, 2, 10, stone_dark);
        buf.fill_rect(ox + 3, oy + 13, 10, 2, stone_dark);
        // Carved cross & hairline crack
        buf.fill_rect(ox + 7, oy + 5, 2, 5, stone_hi);
        buf.fill_rect(ox + 6, oy + 6, 4, 2, stone_hi);
        buf.set_pixel(ox + 5, oy + 10, kGreenDark);
        buf.set_pixel(ox + 6, oy + 11, kGreen);
        buf.draw_line({static_cast<wope::f32>(ox + 9), static_cast<wope::f32>(oy + 5)},
                      {static_cast<wope::f32>(ox + 7), static_cast<wope::f32>(oy + 9)}, kOutline);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 29: Deeply fractured gravestone with chipped top
        auto [ox, oy] = cell_origin(prop_index::kGravestoneBase + 1U);
        buf.fill_rect(ox + 4, oy + 5, 8, 9, stone_mid);
        buf.fill_rect(ox + 4, oy + 4, 4, 2, stone_hi);
        buf.fill_rect(ox + 10, oy + 6, 2, 8, stone_dark);
        buf.fill_rect(ox + 3, oy + 13, 10, 2, stone_dark);
        buf.draw_line({static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 5)},
                      {static_cast<wope::f32>(ox + 6), static_cast<wope::f32>(oy + 12)}, kOutline);
        buf.draw_line({static_cast<wope::f32>(ox + 7), static_cast<wope::f32>(oy + 8)},
                      {static_cast<wope::f32>(ox + 11), static_cast<wope::f32>(oy + 10)}, kOutline);
        buf.fill_rect(ox + 11, oy + 3, 2, 2, stone_hi);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 30: Crumbling gravestone toppling sideways into chunks
        auto [ox, oy] = cell_origin(prop_index::kGravestoneBase + 2U);
        buf.fill_rect(ox + 3, oy + 10, 7, 4, stone_dark);
        buf.fill_rect(ox + 4, oy + 9, 5, 2, stone_mid);
        // Falling upper slab & flying masonry chips
        buf.fill_rect(ox + 8, oy + 6, 5, 6, stone_mid);
        buf.fill_rect(ox + 9, oy + 5, 3, 2, stone_hi);
        buf.fill_rect(ox + 3, oy + 5, 3, 2, stone_hi);
        buf.fill_rect(ox + 7, oy + 3, 2, 2, stone_hi);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 31: Stone rubble pile & mossy fragments
        auto [ox, oy] = cell_origin(prop_index::kGravestoneBase + 3U);
        buf.fill_rect(ox + 2, oy + 11, 12, 3, stone_dark);
        buf.fill_rect(ox + 3, oy + 10, 5, 2, stone_mid);
        buf.fill_rect(ox + 9, oy + 10, 4, 2, stone_hi);
        buf.fill_rect(ox + 6, oy + 9, 3, 2, stone_mid);
        buf.set_pixel(ox + 4, oy + 12, kGreenDark);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 4 (32..35): TorchBrazier [Intact, Cracked, Breaking, Smoldering Rubble]
    {
        // 32: Intact brazier (frame 0)
        auto [ox, oy] = cell_origin(prop_index::kTorchBase + 0U);
        buf.fill_rect(ox + 6, oy + 9, 4, 5, kSteelDark);
        buf.fill_rect(ox + 5, oy + 8, 6, 2, kSteel);
        buf.fill_circle(ox + 8, oy + 6, 3, kAmber);
        buf.fill_rect(ox + 7, oy + 4, 2, 3, kGold);
        buf.set_pixel(ox + 8, oy + 3, kWhite);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 33: Cracked/bent sputtering brazier
        auto [ox, oy] = cell_origin(prop_index::kTorchBase + 1U);
        buf.fill_rect(ox + 6, oy + 10, 4, 4, kSteelDark);
        buf.fill_rect(ox + 4, oy + 8, 6, 2, kSteel);
        buf.fill_circle(ox + 7, oy + 6, 2, kAmber);
        buf.set_pixel(ox + 7, oy + 5, kGold);
        buf.set_pixel(ox + 10, oy + 4, kAmber);
        buf.set_pixel(ox + 11, oy + 6, kCrimsonBright);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 34: Toppling brazier spilling burning coals
        auto [ox, oy] = cell_origin(prop_index::kTorchBase + 2U);
        buf.fill_rect(ox + 3, oy + 10, 6, 3, kSteelDark);
        buf.fill_rect(ox + 7, oy + 8, 4, 3, kSteel);
        buf.fill_circle(ox + 11, oy + 7, 2, kAmber);
        buf.set_pixel(ox + 11, oy + 7, kWhite);
        buf.set_pixel(ox + 9, oy + 5, kGold);
        buf.set_pixel(ox + 4, oy + 7, kCrimsonBright);
        add_outline_region(buf, ox, oy, 16, 16);
    }
    {
        // 35: Fallen brazier rubble with glowing embers
        auto [ox, oy] = cell_origin(prop_index::kTorchBase + 3U);
        buf.fill_rect(ox + 3, oy + 11, 10, 3, ash_dark);
        buf.fill_rect(ox + 4, oy + 10, 5, 2, kSteelDark);
        buf.fill_rect(ox + 9, oy + 11, 3, 2, kSteel);
        buf.set_pixel(ox + 7, oy + 11, kAmber);
        buf.set_pixel(ox + 10, oy + 10, kCrimsonBright);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 36: Torch Brazier Flame Flicker (frame 1 for animated intact braziers)
    {
        auto [ox, oy] = cell_origin(prop_index::kTorchFlicker);
        buf.fill_rect(ox + 6, oy + 9, 4, 5, kSteelDark);
        buf.fill_rect(ox + 5, oy + 8, 6, 2, kSteel);
        buf.fill_circle(ox + 8, oy + 6, 3, kCrimsonBright);
        buf.fill_rect(ox + 6, oy + 5, 3, 3, kAmber);
        buf.fill_rect(ox + 7, oy + 3, 2, 4, kGold);
        buf.set_pixel(ox + 7, oy + 2, kWhite);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // 37: Scorch Decal (charred blast crater for exploded cursed barrels)
    {
        auto [ox, oy] = cell_origin(prop_index::kScorchDecal);
        for (wope::i32 dy = -6; dy <= 6; ++dy) {
            for (wope::i32 dx = -6; dx <= 6; ++dx) {
                const wope::i32 d2 = dx * dx + dy * dy;
                if (d2 <= 16) {
                    buf.set_pixel(ox + 8 + dx, oy + 8 + dy, kOutline);
                } else if (d2 <= 32 && (((dx + dy) & 1) == 0)) {
                    buf.set_pixel(ox + 8 + dx, oy + 8 + dy, ash_dark);
                }
            }
        }
        buf.set_pixel(ox + 7, oy + 8, kCrimsonDark);
        buf.set_pixel(ox + 9, oy + 7, kCrimsonDark);
    }

    // 38: Ash Smudge Decal (cutout dithered dust ring)
    {
        auto [ox, oy] = cell_origin(prop_index::kAshDecal);
        for (wope::i32 dy = -5; dy <= 5; ++dy) {
            for (wope::i32 dx = -5; dx <= 5; ++dx) {
                const wope::i32 d2 = dx * dx + dy * dy;
                if (d2 <= 22 && (((dx ^ dy) & 1) == 0)) {
                    buf.set_pixel(ox + 8 + dx, oy + 8 + dy, d2 <= 9 ? ash_dark : ash_mid);
                }
            }
        }
    }

    // 39: Glowing Ember Cluster
    {
        auto [ox, oy] = cell_origin(prop_index::kEmberDecal);
        buf.fill_rect(ox + 5, oy + 6, 2, 2, kAmber);
        buf.fill_rect(ox + 9, oy + 8, 2, 2, kCrimsonBright);
        buf.set_pixel(ox + 7, oy + 10, kGold);
        buf.set_pixel(ox + 6, oy + 6, kWhite);
        add_outline_region(buf, ox, oy, 16, 16);
    }

    // Row 5 (40..47): Pre-baked 4-stage progressive cutout Bayer smoke puffs
    // (ash grey 40..43, crimson/ember 44..47). Strictly 0/255 cutout alpha.
    auto bake_smoke_stages = [&](wope::u32 base_idx, Color dark_col, Color mid_col,
                                 Color light_col) {
        // Stage 0: Dense dark rising core with secondary lobe and mid-tone crest.
        {
            auto [ox, oy] = cell_origin(base_idx + 0U);
            buf.fill_circle(ox + 8, oy + 8, 4, dark_col);
            buf.fill_circle(ox + 10, oy + 7, 3, dark_col);
            buf.fill_circle(ox + 7, oy + 7, 2, mid_col);
        }
        // Stage 1: Billowing mid-tone plume with dark underside and light crest.
        {
            auto [ox, oy] = cell_origin(base_idx + 1U);
            buf.fill_circle(ox + 8, oy + 9, 5, dark_col);
            buf.fill_circle(ox + 8, oy + 8, 5, mid_col);
            buf.fill_circle(ox + 10, oy + 7, 4, mid_col);
            buf.fill_circle(ox + 7, oy + 6, 2, light_col);
        }
        // Stage 2: 50% checkerboard Bayer-dithered thinning smoke.
        {
            auto [ox, oy] = cell_origin(base_idx + 2U);
            for (wope::i32 dy = -6; dy <= 6; ++dy) {
                for (wope::i32 dx = -6; dx <= 6; ++dx) {
                    const wope::i32 d2_main = dx * dx + dy * dy;
                    const wope::i32 d2_lobe = (dx - 2) * (dx - 2) + (dy + 1) * (dy + 1);
                    if ((d2_main <= 36 || d2_lobe <= 20) && (((dx + dy) & 1) == 0)) {
                        const Color col = (dy > 1) ? mid_col : light_col;
                        buf.set_pixel(ox + 8 + dx, oy + 8 + dy, col);
                    }
                }
            }
        }
        // Stage 3: 25% sparse Bayer-dithered fading wisp.
        {
            auto [ox, oy] = cell_origin(base_idx + 3U);
            for (wope::i32 dy = -6; dy <= 6; ++dy) {
                for (wope::i32 dx = -6; dx <= 6; ++dx) {
                    if (dx * dx + dy * dy <= 40 && ((dx & 1) == 0) && ((dy & 1) == 0)) {
                        buf.set_pixel(ox + 8 + dx, oy + 8 + dy, light_col);
                    }
                }
            }
        }
    };

    bake_smoke_stages(prop_index::kSmokeBase, Color{38U, 34U, 46U, 255U},
                      Color{94U, 90U, 106U, 255U}, Color{174U, 170U, 186U, 255U});
    bake_smoke_stages(prop_index::kSmokeCrimsonBase, Color{40U, 20U, 28U, 255U},
                      Color{110U, 44U, 56U, 255U}, Color{186U, 134U, 144U, 255U});

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_icon_sheet_rgba() {
    PixelBuffer buf(kIconSheetWidth, kIconSheetHeight, kTransparent);

    auto draw_icon_bg = [&](wope::u32 idx, Color border) {
        const wope::i32 ox = static_cast<wope::i32>(idx * kIconSize);
        buf.fill_rect(ox, 0, 12, 12, Color{24U, 20U, 34U, 255U});
        buf.stroke_rect(ox, 0, 12, 12, border);
        // Chamfered 1px transparent corners for a crisp 16-bit icon frame.
        buf.set_pixel(ox, 0, kTransparent);
        buf.set_pixel(ox + 11, 0, kTransparent);
        buf.set_pixel(ox, 11, kTransparent);
        buf.set_pixel(ox + 11, 11, kTransparent);
    };

    // 0: Whip
    draw_icon_bg(0U, kCrimson);
    buf.draw_line({2.0F, 9.0F}, {5.0F, 6.0F}, kLeather);
    buf.draw_line({5.0F, 6.0F}, {9.0F, 3.0F}, kCrimsonBright);
    buf.draw_line({9.0F, 3.0F}, {10.0F, 7.0F}, kWhite);

    // 1: Magic Wand
    draw_icon_bg(1U, kCyan);
    buf.draw_line({12.0F + 2.0F, 9.0F}, {12.0F + 8.0F, 3.0F}, kGold);
    buf.fill_rect(12 + 7, 2, 3, 3, kCyan);
    buf.set_pixel(12 + 8, 3, kWhite);

    // 2: Silver Knife
    draw_icon_bg(2U, kSilver);
    buf.draw_line({24.0F + 2.0F, 9.0F}, {24.0F + 4.0F, 7.0F}, kLeather);
    buf.draw_line({24.0F + 4.0F, 7.0F}, {24.0F + 9.0F, 2.0F}, kWhite);

    // 3: Garlic Aura
    draw_icon_bg(3U, kGreen);
    buf.fill_circle(36 + 6, 6, 3, kBone);
    buf.set_pixel(36 + 6, 2, kGreen);
    buf.set_pixel(36 + 5, 5, kWhite);

    // 4: Orbital Grimoire
    draw_icon_bg(4U, kGold);
    buf.fill_rect(48 + 3, 2, 6, 8, kBlue);
    buf.fill_rect(48 + 3, 2, 2, 8, kGold);
    buf.fill_rect(48 + 6, 4, 2, 4, kCyan);

    // 5: Storm Ring (Lightning)
    draw_icon_bg(5U, kCyan);
    buf.draw_line({60.0F + 7.0F, 2.0F}, {60.0F + 4.0F, 6.0F}, kCyan);
    buf.draw_line({60.0F + 4.0F, 6.0F}, {60.0F + 7.0F, 6.0F}, kWhite);
    buf.draw_line({60.0F + 7.0F, 6.0F}, {60.0F + 4.0F, 10.0F}, kGold);

    // Passives (indices 6..12)
    // 6: Hollow Heart
    draw_icon_bg(6U, kCrimsonBright);
    buf.fill_rect(72 + 3, 3, 2, 3, kCrimsonBright);
    buf.fill_rect(72 + 7, 3, 2, 3, kCrimsonBright);
    buf.fill_rect(72 + 4, 5, 4, 3, kCrimson);
    buf.fill_rect(72 + 5, 8, 2, 2, kCrimsonDark);

    // 7: Empty Tome
    draw_icon_bg(7U, kCyan);
    buf.fill_rect(84 + 3, 2, 6, 8, kCyanDark);
    buf.fill_rect(84 + 4, 3, 4, 6, kWhite);

    // 8: Swift Boots
    draw_icon_bg(8U, kGreen);
    buf.fill_rect(96 + 4, 3, 3, 5, kGreen);
    buf.fill_rect(96 + 4, 7, 5, 2, kGold);
    buf.set_pixel(96 + 3, 4, kWhite);

    // 9: Iron Plate
    draw_icon_bg(9U, kSilver);
    buf.fill_rect(108 + 3, 2, 6, 6, kSteel);
    buf.fill_rect(108 + 4, 3, 4, 4, kSilver);
    buf.fill_rect(108 + 5, 8, 2, 2, kSteelDark);

    // 10: Crimson Might
    draw_icon_bg(10U, kAmber);
    buf.fill_rect(120 + 5, 2, 2, 8, kAmber);
    buf.fill_rect(120 + 3, 5, 6, 2, kGold);
    buf.set_pixel(120 + 5, 3, kWhite);

    // 11: Duplicator
    draw_icon_bg(11U, kGold);
    buf.stroke_rect(132 + 3, 3, 6, 6, kGold);
    buf.fill_rect(132 + 5, 2, 2, 2, kCyan);

    // 12: Attractorb
    draw_icon_bg(12U, kViolet);
    buf.fill_circle(144 + 6, 6, 3, kViolet);
    buf.set_pixel(144 + 5, 5, kWhite);

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

}  // namespace crimson_survivor
