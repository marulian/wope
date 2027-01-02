#include "fpc_art.hpp"

#include <cmath>
#include <utility>

#include "wope/core/rng.hpp"
#include "wope/renderer/pixel_buffer.hpp"
#include "wope/renderer/renderer.hpp"

namespace florida_phone_call {

namespace {

using wope::Color;
using wope::PixelBuffer;

constexpr Color kTransparent{0U, 0U, 0U, 0U};

// Core 80s neon Miami synthwave pixel-art palette (strictly opaque a=255; cutout alpha is 0/255).
constexpr Color kInk = palette::kShadowInk;
constexpr Color kMidnight = palette::kMidnightBg;
constexpr Color kDeepViolet = palette::kDeepViolet;
constexpr Color kPanelBg = palette::kPanelBg;
constexpr Color kNeonPink = palette::kNeonPink;
constexpr Color kNeonMagenta = palette::kNeonMagenta;
constexpr Color kNeonCyan = palette::kNeonCyan;
constexpr Color kPalmTeal = palette::kPalmTeal;
constexpr Color kSunsetOrange = palette::kSunsetOrange;
constexpr Color kAcidYellow = palette::kAcidYellow;
constexpr Color kBloodBright = palette::kBloodBright;
constexpr Color kBloodDark = palette::kBloodDark;
constexpr Color kWhite = palette::kWhite;
constexpr Color kWarmCream = palette::kWarmCream;
constexpr Color kMutedSlate = palette::kMutedSlate;
constexpr Color kGlassCyan = palette::kGlassCyan;
constexpr Color kDangerRed = palette::kDangerRed;
constexpr Color kWoodBrown = palette::kWoodBrown;
constexpr Color kConcreteDark = palette::kConcreteDark;

// Supporting shading tones for crisp 1:1 pixel depth.
constexpr Color kPinkDark{148U, 20U, 88U, 255U};
constexpr Color kCyanDark{20U, 114U, 152U, 255U};
constexpr Color kTealDark{14U, 108U, 96U, 255U};
constexpr Color kTealLight{82U, 232U, 198U, 255U};
constexpr Color kWoodDark{86U, 46U, 30U, 255U};
constexpr Color kWoodHi{188U, 122U, 74U, 255U};
constexpr Color kSilver{198U, 206U, 224U, 255U};
constexpr Color kSteel{118U, 124U, 148U, 255U};
constexpr Color kSteelDark{58U, 60U, 82U, 255U};
constexpr Color kOlive{88U, 116U, 62U, 255U};
constexpr Color kOliveDark{48U, 68U, 38U, 255U};
constexpr Color kOliveHi{134U, 166U, 88U, 255U};
constexpr Color kSkin{236U, 182U, 146U, 255U};
constexpr Color kSkinShade{188U, 126U, 94U, 255U};
constexpr Color kCrimsonDeep{74U, 12U, 26U, 255U};
constexpr Color kSuitShade{166U, 174U, 198U, 255U};
constexpr Color kAsphaltBase{30U, 28U, 44U, 255U};
constexpr Color kAsphaltDark{20U, 18U, 32U, 255U};
constexpr Color kAsphaltHi{46U, 44U, 66U, 255U};

void outline_cell(PixelBuffer& buf, wope::i32 x0, wope::i32 y0, wope::i32 w, wope::i32 h,
                  Color col = kInk) {
    buf.outline_region(x0, y0, w, h, col, false);
}

void draw_asphalt_patch(PixelBuffer& buf, wope::i32 ox, wope::u32 seed) {
    buf.fill_rect(ox, 0, 16, 16, kAsphaltBase);
    for (wope::i32 y = 0; y < 16; ++y) {
        for (wope::i32 x = 0; x < 16; ++x) {
            const wope::u32 h =
                wope::hash_2d(static_cast<wope::u32>(x), static_cast<wope::u32>(y), seed);
            if ((h % 13U) == 0U) {
                buf.set_pixel(ox + x, y, kAsphaltHi);
            } else if ((h % 11U) == 0U) {
                buf.set_pixel(ox + x, y, kAsphaltDark);
            }
        }
    }
}

}  // namespace

std::vector<wope::u8> build_tileset_rgba() {
    PixelBuffer buf(kTilesetWidth, kTilesetHeight, kMidnight);

    auto tile_x = [](TileType t) -> wope::i32 {
        return static_cast<wope::i32>(static_cast<wope::u32>(t) * kTileSize);
    };

    // 0: Void — midnight synthwave background with ultra-faint violet dot grid.
    {
        const wope::i32 ox = tile_x(TileType::Void);
        buf.fill_rect(ox, 0, 16, 16, kMidnight);
        buf.set_pixel(ox + 0, 0, Color{20U, 14U, 38U, 255U});
        buf.set_pixel(ox + 8, 8, Color{20U, 14U, 38U, 255U});
    }

    // 1: Asphalt — gritty Miami street pavement.
    {
        const wope::i32 ox = tile_x(TileType::Asphalt);
        draw_asphalt_patch(buf, ox, 101U);
        // Subtle weathered street curb line hint on bottom row.
        for (wope::i32 x = 2; x < 14; x += 4) {
            buf.set_pixel(ox + x, 14, Color{54U, 50U, 74U, 255U});
        }
    }

    // 2: Sidewalk — sunlit pastel-slate concrete slabs with beveled mortar seams.
    {
        const wope::i32 ox = tile_x(TileType::Sidewalk);
        const Color slab_base{92U, 88U, 114U, 255U};
        const Color slab_hi{126U, 122U, 152U, 255U};
        const Color slab_seam{54U, 50U, 74U, 255U};
        buf.fill_rect(ox, 0, 16, 16, slab_base);
        buf.fill_rect(ox, 0, 16, 1, slab_seam);
        buf.fill_rect(ox, 8, 16, 1, slab_seam);
        buf.fill_rect(ox, 0, 1, 16, slab_seam);
        buf.fill_rect(ox + 8, 0, 1, 16, slab_seam);
        buf.fill_rect(ox + 1, 1, 7, 1, slab_hi);
        buf.fill_rect(ox + 9, 1, 7, 1, slab_hi);
        buf.fill_rect(ox + 1, 9, 7, 1, slab_hi);
        buf.fill_rect(ox + 9, 9, 7, 1, slab_hi);
        for (wope::i32 y = 2; y < 15; ++y) {
            for (wope::i32 x = 2; x < 15; ++x) {
                if (x == 8 || y == 8) {
                    continue;
                }
                const wope::u32 h =
                    wope::hash_2d(static_cast<wope::u32>(x), static_cast<wope::u32>(y), 202U);
                if ((h % 19U) == 0U) {
                    buf.set_pixel(ox + x, y, slab_hi);
                } else if ((h % 23U) == 0U) {
                    buf.set_pixel(ox + x, y, slab_seam);
                }
            }
        }
    }

    // 3: FloorNeonTile — 80s nightclub checkerboard dancefloor with electric neon grout corners.
    {
        const wope::i32 ox = tile_x(TileType::FloorNeonTile);
        const Color tile_a{32U, 20U, 58U, 255U};
        const Color tile_b{46U, 26U, 78U, 255U};
        const Color grout{20U, 12U, 38U, 255U};
        buf.fill_rect(ox + 0, 0, 8, 8, tile_a);
        buf.fill_rect(ox + 8, 0, 8, 8, tile_b);
        buf.fill_rect(ox + 0, 8, 8, 8, tile_b);
        buf.fill_rect(ox + 8, 8, 8, 8, tile_a);
        buf.fill_rect(ox, 0, 16, 1, grout);
        buf.fill_rect(ox, 8, 16, 1, grout);
        buf.fill_rect(ox, 0, 1, 16, grout);
        buf.fill_rect(ox + 8, 0, 1, 16, grout);
        // Subtle glowing synth corner studs.
        buf.set_pixel(ox + 0, 0, kCyanDark);
        buf.set_pixel(ox + 8, 8, kPinkDark);
        buf.set_pixel(ox + 8, 0, Color{72U, 34U, 114U, 255U});
        buf.set_pixel(ox + 0, 8, Color{72U, 34U, 114U, 255U});
        // Inner tile glossy pixel highlights.
        buf.set_pixel(ox + 2, 2, Color{58U, 38U, 96U, 255U});
        buf.set_pixel(ox + 10, 10, Color{58U, 38U, 96U, 255U});
        buf.set_pixel(ox + 10, 2, Color{74U, 42U, 118U, 255U});
        buf.set_pixel(ox + 2, 10, Color{74U, 42U, 118U, 255U});
    }

    // 4: FloorCarpet — plush 80s Miami motel magenta-crimson patterned carpet.
    {
        const wope::i32 ox = tile_x(TileType::FloorCarpet);
        const Color base{88U, 24U, 66U, 255U};
        const Color weave_hi{116U, 34U, 88U, 255U};
        const Color weave_lo{62U, 16U, 48U, 255U};
        buf.fill_rect(ox, 0, 16, 16, base);
        for (wope::i32 y = 0; y < 16; ++y) {
            for (wope::i32 x = 0; x < 16; ++x) {
                const wope::i32 dx = std::abs((x % 8) - 4);
                const wope::i32 dy = std::abs((y % 8) - 4);
                if (dx + dy == 3) {
                    buf.set_pixel(ox + x, y, weave_hi);
                } else if (dx + dy == 0) {
                    buf.set_pixel(ox + x, y, weave_lo);
                } else if (((x + y) & 3) == 0) {
                    buf.set_pixel(ox + x, y, weave_lo);
                }
            }
        }
    }

    // 5: FloorWood — warm sunset hardwood planks.
    {
        const wope::i32 ox = tile_x(TileType::FloorWood);
        const Color plank_a{134U, 78U, 48U, 255U};
        const Color plank_b{118U, 68U, 42U, 255U};
        for (wope::i32 row = 0; row < 4; ++row) {
            const wope::i32 py = row * 4;
            buf.fill_rect(ox, py, 16, 4, (row & 1) == 0 ? plank_a : plank_b);
            buf.fill_rect(ox, py + 3, 16, 1, kWoodDark);
            buf.fill_rect(ox + 1, py, 14, 1, Color{154U, 94U, 58U, 255U});
            const wope::i32 seam_x = (row * 5 + 3) % 16;
            buf.fill_rect(ox + seam_x, py, 1, 3, kWoodDark);
        }
    }

    // 6: FloorConcrete — gritty industrial / rooftop helipad concrete.
    {
        const wope::i32 ox = tile_x(TileType::FloorConcrete);
        const Color conc_base{64U, 62U, 82U, 255U};
        const Color conc_hi{82U, 80U, 104U, 255U};
        const Color conc_lo{44U, 42U, 60U, 255U};
        buf.fill_rect(ox, 0, 16, 16, conc_base);
        buf.fill_rect(ox, 0, 16, 1, conc_lo);
        buf.fill_rect(ox, 0, 1, 16, conc_lo);
        buf.fill_rect(ox + 1, 1, 15, 1, conc_hi);
        for (wope::i32 y = 2; y < 15; ++y) {
            for (wope::i32 x = 2; x < 15; ++x) {
                const wope::u32 h =
                    wope::hash_2d(static_cast<wope::u32>(x), static_cast<wope::u32>(y), 606U);
                if ((h % 17U) == 0U) {
                    buf.set_pixel(ox + x, y, conc_hi);
                } else if ((h % 19U) == 0U) {
                    buf.set_pixel(ox + x, y, conc_lo);
                }
            }
        }
    }

    // 7: WallOuter — heavy Miami stucco/concrete exterior wall with strong top-down 3D depth.
    {
        const wope::i32 ox = tile_x(TileType::WallOuter);
        const Color cap_hi{196U, 190U, 224U, 255U};
        const Color cap_mid{140U, 132U, 172U, 255U};
        const Color face_mid{66U, 56U, 96U, 255U};
        const Color face_lo{38U, 30U, 62U, 255U};
        buf.fill_rect(ox, 0, 16, 16, face_mid);
        // Top cap with clean bevel
        buf.fill_rect(ox, 0, 16, 9, cap_mid);
        buf.fill_rect(ox, 0, 16, 2, cap_hi);
        buf.fill_rect(ox, 0, 1, 9, cap_hi);
        buf.fill_rect(ox, 8, 16, 1, kInk);
        // Masonry lower face
        buf.fill_rect(ox, 9, 16, 6, face_mid);
        buf.fill_rect(ox, 12, 16, 1, face_lo);
        buf.fill_rect(ox + 4, 9, 1, 3, face_lo);
        buf.fill_rect(ox + 12, 9, 1, 3, face_lo);
        buf.fill_rect(ox + 8, 12, 1, 3, face_lo);
        buf.fill_rect(ox, 15, 16, 1, kInk);
    }

    // 8: WallInterior — crisp Hotline Miami plum/violet interior partition wall.
    {
        const wope::i32 ox = tile_x(TileType::WallInterior);
        const Color top_fill{72U, 46U, 102U, 255U};
        const Color top_rim{134U, 92U, 168U, 255U};
        const Color wall_side{42U, 26U, 66U, 255U};
        buf.fill_rect(ox, 0, 16, 16, wall_side);
        buf.fill_rect(ox, 0, 16, 11, top_fill);
        buf.stroke_rect(ox, 0, 16, 11, kInk);
        buf.fill_rect(ox + 1, 1, 14, 1, top_rim);
        buf.fill_rect(ox + 1, 9, 14, 1, Color{54U, 32U, 82U, 255U});
        buf.fill_rect(ox, 15, 16, 1, kInk);
    }

    // 9: WallNeonTrim — club wall inlaid with blazing neon magenta + cyan light strip.
    {
        const wope::i32 ox = tile_x(TileType::WallNeonTrim);
        buf.fill_rect(ox, 0, 16, 16, kDeepViolet);
        buf.fill_rect(ox, 0, 16, 11, Color{54U, 26U, 84U, 255U});
        buf.stroke_rect(ox, 0, 16, 11, kInk);
        // Glowing neon tube across top cap
        buf.fill_rect(ox + 1, 3, 14, 5, kPinkDark);
        buf.fill_rect(ox + 1, 4, 14, 3, kNeonPink);
        buf.fill_rect(ox + 2, 5, 12, 1, kWhite);
        // Electric cyan end-caps
        buf.fill_rect(ox + 1, 4, 2, 3, kNeonCyan);
        buf.fill_rect(ox + 13, 4, 2, 3, kNeonCyan);
        // Reflected pink glow on lower wall face
        buf.fill_rect(ox, 11, 16, 2, kPinkDark);
        buf.fill_rect(ox, 15, 16, 1, kInk);
    }

    // 10: GlassWindow — crisp top-down framed breakable plate glass.
    {
        const wope::i32 ox = tile_x(TileType::GlassWindow);
        buf.fill_rect(ox, 0, 16, 16, Color{24U, 34U, 54U, 255U});
        // Dark metallic perimeter frame
        buf.fill_rect(ox, 0, 16, 2, kSteelDark);
        buf.fill_rect(ox, 14, 16, 2, kSteelDark);
        buf.fill_rect(ox, 0, 2, 16, kSteelDark);
        buf.fill_rect(ox + 14, 0, 2, 16, kSteelDark);
        buf.fill_rect(ox + 1, 1, 14, 1, kSteel);
        // Translucent-styled cyan glass pane
        buf.fill_rect(ox + 2, 2, 12, 12, kCyanDark);
        buf.fill_rect(ox + 3, 3, 10, 10, Color{56U, 178U, 214U, 255U});
        // Crisp diagonal specular reflections
        buf.draw_line({static_cast<wope::f32>(ox + 4), 11.0F},
                      {static_cast<wope::f32>(ox + 10), 4.0F}, kGlassCyan);
        buf.draw_line({static_cast<wope::f32>(ox + 5), 11.0F},
                      {static_cast<wope::f32>(ox + 11), 4.0F}, kWhite);
        buf.draw_line({static_cast<wope::f32>(ox + 4), 7.0F},
                      {static_cast<wope::f32>(ox + 7), 4.0F}, kGlassCyan);
        buf.stroke_rect(ox + 2, 2, 12, 12, kNeonCyan);
    }

    // 11: GlassShattered — broken frame with jagged glass teeth & sparkling floor shards.
    {
        const wope::i32 ox = tile_x(TileType::GlassShattered);
        buf.fill_rect(ox, 0, 16, 16, Color{42U, 38U, 58U, 255U});
        // Remaining outer frame corners
        buf.fill_rect(ox, 0, 16, 2, kSteelDark);
        buf.fill_rect(ox, 14, 16, 2, kSteelDark);
        buf.fill_rect(ox, 0, 2, 16, kSteelDark);
        buf.fill_rect(ox + 14, 0, 2, 16, kSteelDark);
        // Jagged remaining glass shards stuck in frame
        buf.fill_rect(ox + 2, 2, 3, 2, kGlassCyan);
        buf.set_pixel(ox + 3, 4, kWhite);
        buf.fill_rect(ox + 11, 2, 3, 2, kCyanDark);
        buf.set_pixel(ox + 12, 3, kWhite);
        buf.fill_rect(ox + 2, 12, 2, 2, kCyanDark);
        buf.fill_rect(ox + 11, 11, 3, 3, kGlassCyan);
        buf.set_pixel(ox + 11, 11, kWhite);
        // Scattered sparkling splinters across the sill
        buf.set_pixel(ox + 5, 7, kWhite);
        buf.set_pixel(ox + 6, 8, kGlassCyan);
        buf.set_pixel(ox + 9, 6, kNeonCyan);
        buf.set_pixel(ox + 8, 10, kWhite);
        buf.set_pixel(ox + 4, 10, kGlassCyan);
    }

    // 12: LowCover — waist-high 80s Miami bar counter / tactical cover (shoot over, blocks walk).
    {
        const wope::i32 ox = tile_x(TileType::LowCover);
        buf.fill_rect(ox, 0, 16, 16, Color{40U, 28U, 56U, 255U});
        // Recessed counter body
        buf.fill_rect(ox + 1, 1, 14, 14, kTealDark);
        buf.fill_rect(ox + 2, 2, 12, 10, kPalmTeal);
        buf.fill_rect(ox + 2, 2, 12, 2, kTealLight);
        // Neon-pink counter trim & wood front lip
        buf.fill_rect(ox + 2, 11, 12, 2, kNeonPink);
        buf.fill_rect(ox + 2, 13, 12, 2, kWoodDark);
        buf.stroke_rect(ox + 1, 1, 14, 14, kInk);
    }

    // 13: DoorFrame — metallic threshold & jamb posts for kickable swing doors.
    {
        const wope::i32 ox = tile_x(TileType::DoorFrame);
        buf.fill_rect(ox, 0, 16, 16, Color{56U, 50U, 72U, 255U});
        // Metal threshold plate
        buf.fill_rect(ox + 2, 5, 12, 6, kSteelDark);
        buf.fill_rect(ox + 3, 6, 10, 4, kSteel);
        buf.fill_rect(ox + 3, 7, 10, 1, kSilver);
        // Left & right structural door jambs
        buf.fill_rect(ox, 0, 2, 16, kConcreteDark);
        buf.fill_rect(ox + 14, 0, 2, 16, kConcreteDark);
        buf.fill_rect(ox + 1, 1, 1, 14, kMutedSlate);
        buf.fill_rect(ox + 14, 1, 1, 14, kMutedSlate);
    }

    // 14: PhoneBooth — illuminated cyan/magenta sidewalk booth pad.
    {
        const wope::i32 ox = tile_x(TileType::PhoneBooth);
        buf.fill_rect(ox, 0, 16, 16, Color{68U, 64U, 92U, 255U});
        buf.stroke_rect(ox + 1, 1, 14, 14, kNeonCyan);
        buf.fill_rect(ox + 2, 2, 12, 12, Color{34U, 22U, 62U, 255U});
        buf.stroke_rect(ox + 3, 3, 10, 10, kNeonPink);
        buf.fill_rect(ox + 6, 6, 4, 4, kPinkDark);
    }

    // 15: ExitZone — getaway parking bay on asphalt with neon cyan & sunset-gold markers.
    {
        const wope::i32 ox = tile_x(TileType::ExitZone);
        draw_asphalt_patch(buf, ox, 909U);
        // Bright corner brackets
        buf.fill_rect(ox + 1, 1, 5, 2, kNeonCyan);
        buf.fill_rect(ox + 1, 1, 2, 5, kNeonCyan);
        buf.fill_rect(ox + 10, 1, 5, 2, kNeonCyan);
        buf.fill_rect(ox + 13, 1, 2, 5, kNeonCyan);
        buf.fill_rect(ox + 1, 13, 5, 2, kNeonCyan);
        buf.fill_rect(ox + 1, 10, 2, 5, kNeonCyan);
        buf.fill_rect(ox + 10, 13, 5, 2, kNeonCyan);
        buf.fill_rect(ox + 13, 10, 2, 5, kNeonCyan);
        // Center sunset-gold arrow chevron
        buf.fill_rect(ox + 6, 7, 4, 2, kAcidYellow);
        buf.set_pixel(ox + 8, 6, kAcidYellow);
        buf.set_pixel(ox + 8, 9, kAcidYellow);
    }

    // 16: HazardStripe — bold 45-degree yellow/black helipad & boss-arena warning stripes.
    {
        const wope::i32 ox = tile_x(TileType::HazardStripe);
        for (wope::i32 y = 0; y < 16; ++y) {
            for (wope::i32 x = 0; x < 16; ++x) {
                const bool yellow = (((x + y) / 4) & 1) == 0;
                if (yellow) {
                    const bool hi = ((x + y) % 4) == 0;
                    buf.set_pixel(ox + x, y, hi ? kAcidYellow : kSunsetOrange);
                } else {
                    buf.set_pixel(ox + x, y, Color{22U, 18U, 30U, 255U});
                }
            }
        }
        buf.stroke_rect(ox, 0, 16, 16, kInk);
    }

    return buf.take_sanitized(wope::TextureAlphaMode::Opaque);
}

std::vector<wope::u8> build_actor_sheet_rgba() {
    PixelBuffer buf(kActorSheetWidth, kActorSheetHeight, kTransparent);

    // Helper: draws a top-down humanoid facing RIGHT (+X) inside a 16x16 cell.
    // Frames: 0=idle/walkA, 1=walkB, 2=attack/lunge, 3=stunned/reeling.
    auto draw_topdown_actor = [&](ActorRow row, wope::u32 frame, Color torso, Color torso_hi,
                                  Color sleeve, Color head_main, Color head_accent, Color accent_tip,
                                  bool broad_shoulders, bool rooster_mask, bool has_mohawk,
                                  bool has_shades) {
        const wope::i32 ox = static_cast<wope::i32>(frame * kActorSpriteSize);
        const wope::i32 oy = static_cast<wope::i32>(static_cast<wope::u32>(row) * kActorSpriteSize);

        if (frame == 3U) {
            // Frame 3: Stunned / knocked back sprawling posture + spinning neon dizzy stars.
            buf.fill_rect(ox + 3, oy + 5, 8, 6, torso);
            buf.fill_rect(ox + 4, oy + 6, 5, 4, torso_hi);
            // Flailing arms
            buf.fill_rect(ox + 2, oy + 3, 4, 2, sleeve);
            buf.fill_rect(ox + 2, oy + 11, 4, 2, sleeve);
            // Tilted head
            buf.fill_circle(ox + 9, oy + 8, 3, head_main);
            buf.set_pixel(ox + 10, oy + 7, head_accent);
            // Dizzy impact stars
            buf.set_pixel(ox + 13, oy + 3, kAcidYellow);
            buf.set_pixel(ox + 14, oy + 5, kNeonCyan);
            buf.set_pixel(ox + 12, oy + 12, kAcidYellow);
            buf.set_pixel(ox + 14, oy + 10, kNeonPink);
            outline_cell(buf, ox, oy, 16, 16);
            return;
        }

        const wope::i32 stride = (frame == 1U) ? 1 : ((frame == 0U) ? -1 : 0);
        const wope::i32 lunge = (frame == 2U) ? 2 : 0;
        const wope::i32 sh_half = broad_shoulders ? 5 : 4;

        // Feet peeking out behind/front on walk stride.
        buf.fill_rect(ox + 4 + stride, oy + 4, 3, 2, kSteelDark);
        buf.fill_rect(ox + 4 - stride, oy + 10, 3, 2, kSteelDark);

        // Broad top-down shoulders & jacket/vest torso.
        buf.fill_rect(ox + 4, oy + 8 - sh_half, 6, sh_half * 2, torso);
        buf.fill_rect(ox + 5, oy + 8 - sh_half + 1, 4, sh_half * 2 - 2, torso_hi);

        // Left & right sleeves / arms reaching forward (+X).
        const wope::i32 arm_reach = 3 + lunge;
        buf.fill_rect(ox + 7, oy + 8 - sh_half - 1, arm_reach, 3, sleeve);
        buf.fill_rect(ox + 7, oy + 8 + sh_half - 2, arm_reach, 3, sleeve);

        // Hands / weapon-grip front accent.
        buf.fill_rect(ox + 7 + arm_reach, oy + 8 - sh_half, 2, 2, kSkin);
        buf.fill_rect(ox + 7 + arm_reach, oy + 8 + sh_half - 2, 2, 2, kSkin);
        if (frame == 2U) {
            // Attack flash / strike forward cue.
            buf.fill_rect(ox + 11 + lunge - 1, oy + 5, 2, 6, accent_tip);
            buf.set_pixel(ox + 13, oy + 7, kWhite);
            buf.set_pixel(ox + 13, oy + 8, kWhite);
        }

        // Top-down head (centered slightly forward so facing right reads cleanly).
        const wope::i32 hx = ox + 7 + (lunge / 2);
        const wope::i32 hy = oy + 8;
        buf.fill_circle(hx, hy, 3, head_main);
        buf.fill_rect(hx - 1, hy - 2, 3, 4, head_main);

        if (rooster_mask) {
            // Iconic Hotline rooster mask: crimson comb crest + golden beak pointing right!
            buf.fill_rect(hx - 2, hy - 1, 3, 2, kDangerRed);
            buf.set_pixel(hx - 3, hy, kNeonPink);
            buf.fill_rect(hx + 3, hy - 1, 2, 2, kAcidYellow);  // sharp beak pointing +X
            buf.set_pixel(hx + 2, hy - 2, kInk);               // left eye
            buf.set_pixel(hx + 2, hy + 1, kInk);               // right eye
            // Varsity jacket collar & stripe
            buf.set_pixel(ox + 4, oy + 7, kNeonPink);
            buf.set_pixel(ox + 4, oy + 8, kNeonPink);
        } else {
            if (has_mohawk) {
                // Punk neon-pink mohawk strip running back-to-front.
                buf.fill_rect(hx - 3, hy - 1, 6, 2, head_accent);
                buf.set_pixel(hx + 2, hy, kWhite);
            } else {
                // Hair cap on back of head + skin face edge on right.
                buf.fill_rect(hx + 1, hy - 2, 2, 4, kSkin);
                buf.fill_rect(hx - 2, hy - 2, 3, 4, head_accent);
            }
            if (has_shades) {
                // 80s dark aviator / visor sunglasses facing right.
                buf.fill_rect(hx + 2, hy - 2, 1, 5, kInk);
                buf.set_pixel(hx + 2, hy - 1, accent_tip);
                buf.set_pixel(hx + 2, hy + 1, accent_tip);
            }
        }

        outline_cell(buf, ox, oy, 16, 16);
    };

    for (wope::u32 f = 0U; f < kActorSheetCols; ++f) {
        // Row 0: Player — Hotline varsity letterman jacket (sunset gold/cream + teal sleeves) +
        // iconic white rooster animal mask with crimson comb & golden beak!
        draw_topdown_actor(ActorRow::Player, f, kSunsetOrange, kWarmCream, kPalmTeal, kWhite,
                           kDangerRed, kNeonCyan, false, true, false, false);

        // Row 1: BatThug — street bruiser in teal tank top + hot-pink mohawk.
        draw_topdown_actor(ActorRow::BatThug, f, kTealDark, kPalmTeal, kSkinShade, kSkin, kNeonPink,
                           kSunsetOrange, false, false, true, false);

        // Row 2: PistolMobster — sleek white Miami Vice cartel suit + cyan shirt + dark shades.
        draw_topdown_actor(ActorRow::PistolMobster, f, kSuitShade, kWhite, kWhite, kSkin,
                           Color{36U, 28U, 48U, 255U}, kNeonCyan, false, false, false, true);

        // Row 3: ShotgunEnforcer — broad-shouldered dark tactical armor + magenta pauldrons + visor.
        draw_topdown_actor(ActorRow::ShotgunEnforcer, f, kConcreteDark, kSteel, kNeonMagenta,
                           kSteelDark, kConcreteDark, kNeonPink, true, false, false, true);
    }

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_boss_sheet_rgba() {
    PixelBuffer buf(kBossSheetWidth, kBossSheetHeight, kTransparent);

    // 24x24 hulking cartel warlord "EL COMANDANTE" wielding a massive shoulder-mounted RPG-87
    // Rocket Launcher pointing RIGHT (+X).
    // Row 0 = Normal (crimson/gold general coat), Row 1 = Enraged Phase 3 (blazing neon-magenta/red).
    // Cols: 0=idle, 1=stomp/walk, 2=aim/telegraph, 3=fire/recoil with huge backblast!
    for (wope::u32 row = 0U; row < kBossSheetRows; ++row) {
        const bool enraged = (row == 1U);
        const Color coat_dark = enraged ? kPinkDark : kCrimsonDeep;
        const Color coat_main = enraged ? kDangerRed : kBloodBright;
        const Color pauldron = enraged ? kNeonPink : kAcidYellow;
        const Color pauldron_hi = enraged ? kWhite : kWarmCream;
        const Color tube_main = enraged ? Color{92U, 44U, 64U, 255U} : kOlive;
        const Color tube_dark = enraged ? Color{54U, 22U, 38U, 255U} : kOliveDark;
        const Color tube_hi = enraged ? kNeonPink : kOliveHi;

        for (wope::u32 f = 0U; f < kBossSheetCols; ++f) {
            const wope::i32 ox = static_cast<wope::i32>(f * kBossSpriteSize);
            const wope::i32 oy = static_cast<wope::i32>(row * kBossSpriteSize);

            const wope::i32 stomp = (f == 1U) ? 1 : 0;
            const wope::i32 recoil = (f == 3U) ? -2 : ((f == 2U) ? 1 : 0);

            // Heavy combat boots
            buf.fill_rect(ox + 4 + stomp, oy + 4, 4, 3, kSteelDark);
            buf.fill_rect(ox + 4 - stomp, oy + 17, 4, 3, kSteelDark);

            // Massive broad armored torso & general trenchcoat shoulders
            buf.fill_rect(ox + 4, oy + 4, 11, 16, coat_dark);
            buf.fill_rect(ox + 5, oy + 5, 9, 14, coat_main);

            // Heavy golden/neon shoulder pauldrons
            buf.fill_rect(ox + 5, oy + 3, 6, 4, pauldron);
            buf.fill_rect(ox + 6, oy + 3, 4, 2, pauldron_hi);
            buf.fill_rect(ox + 5, oy + 17, 6, 4, pauldron);
            buf.fill_rect(ox + 6, oy + 19, 4, 2, pauldron_hi);

            // Armored chest straps & buckle
            buf.fill_rect(ox + 8, oy + 7, 3, 10, kSteelDark);
            buf.fill_rect(ox + 9, oy + 10, 2, 4, kAcidYellow);

            // Left supporting arm bracing the launcher
            buf.fill_rect(ox + 12, oy + 5, 4, 4, coat_dark);
            buf.fill_rect(ox + 14, oy + 7, 3, 3, kSkin);

            // Hulking head with military beret & glowing shades
            const wope::i32 hx = ox + 10 + (recoil / 2);
            const wope::i32 hy = oy + 11;
            buf.fill_circle(hx, hy, 4, kSkin);
            buf.fill_rect(hx - 4, hy - 3, 5, 6, enraged ? kNeonMagenta : kBloodDark);  // beret
            buf.fill_rect(hx - 2, hy - 3, 2, 2, kAcidYellow);                         // gold star badge
            buf.fill_rect(hx + 2, hy - 3, 2, 6, kInk);                                // shades
            buf.set_pixel(hx + 3, hy - 1, enraged ? kWhite : kNeonCyan);              // eye glint
            buf.set_pixel(hx + 3, hy + 1, enraged ? kWhite : kNeonCyan);

            // CHUNKY SHOULDER-MOUNTED RPG-87 ROCKET LAUNCHER (lower/right side, y=13..20)
            const wope::i32 lx = ox + 4 + recoil;
            const wope::i32 ly = oy + 14;
            // Rear exhaust cone bell
            buf.fill_rect(lx - 2, ly - 1, 3, 6, kSteelDark);
            buf.fill_rect(lx - 1, ly, 2, 4, kSteel);
            // Main launcher barrel tube
            buf.fill_rect(lx + 1, ly, 14, 4, tube_dark);
            buf.fill_rect(lx + 1, ly + 1, 14, 2, tube_main);
            buf.fill_rect(lx + 2, ly + 1, 12, 1, tube_hi);
            // Mid barrel grip & brass sight collar
            buf.fill_rect(lx + 7, ly - 1, 3, 6, kSteelDark);
            buf.fill_rect(lx + 8, ly - 1, 1, 6, kAcidYellow);
            // Muzzle collar
            buf.fill_rect(lx + 14, ly - 1, 2, 6, kSteel);

            // Protruding warhead (frames 0, 1, 2 — launched away on frame 3!)
            if (f != 3U) {
                buf.fill_rect(lx + 16, ly, 3, 4, kDangerRed);
                buf.fill_rect(lx + 17, ly + 1, 3, 2, kSunsetOrange);
                buf.set_pixel(lx + 19, ly + 1, kWhite);
                buf.set_pixel(lx + 19, ly + 2, kAcidYellow);
            }

            // Frame 2: Telegraph laser-charge glow at muzzle!
            if (f == 2U) {
                buf.fill_rect(ox + 20, ly, 3, 4, kNeonPink);
                buf.fill_rect(ox + 21, ly + 1, 2, 2, kWhite);
                buf.set_pixel(ox + 23, ly + 1, kDangerRed);
                buf.set_pixel(ox + 23, ly + 2, kDangerRed);
            }

            // Frame 3: Huge fiery RPG backblast behind rear bell + muzzle flash!
            if (f == 3U) {
                // Backblast cone on left
                buf.fill_rect(ox + 0, ly - 2, 3, 8, kSunsetOrange);
                buf.fill_rect(ox + 1, ly - 1, 2, 6, kAcidYellow);
                buf.fill_rect(ox + 2, ly + 1, 1, 2, kWhite);
                // Muzzle blast on right
                buf.fill_rect(ox + 16, ly - 2, 5, 8, kSunsetOrange);
                buf.fill_rect(ox + 17, ly - 1, 4, 6, kAcidYellow);
                buf.fill_rect(ox + 18, ly + 1, 3, 2, kWhite);
            }

            // Enraged phase-3 overheat sparks on armor
            if (enraged) {
                buf.set_pixel(ox + 6, oy + 7, kNeonCyan);
                buf.set_pixel(ox + 7, oy + 15, kAcidYellow);
                buf.set_pixel(ox + 13, oy + 6, kNeonPink);
            }

            outline_cell(buf, ox, oy, 24, 24);
        }
    }

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_props_sheet_rgba() {
    PixelBuffer buf(kPropSheetWidth, kPropSheetHeight, kTransparent);

    auto cell_origin = [](PropSpriteId id) -> std::pair<wope::i32, wope::i32> {
        const auto idx = static_cast<wope::u32>(id);
        return {static_cast<wope::i32>((idx % kPropSheetCols) * kPropSpriteSize),
                static_cast<wope::i32>((idx / kPropSheetCols) * kPropSpriteSize)};
    };

    // --- Row 0 (0..7): Weapons & Ordnance ---

    // 0: WeaponBat — classic Louisville slugger baseball bat with white grip tape & gold band.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::WeaponBat);
        buf.draw_line({static_cast<wope::f32>(ox + 2), static_cast<wope::f32>(oy + 13)},
                      {static_cast<wope::f32>(ox + 5), static_cast<wope::f32>(oy + 10)}, kWhite, 2);
        buf.draw_line({static_cast<wope::f32>(ox + 5), static_cast<wope::f32>(oy + 10)},
                      {static_cast<wope::f32>(ox + 12), static_cast<wope::f32>(oy + 3)}, kWoodBrown,
                      3);
        buf.draw_line({static_cast<wope::f32>(ox + 7), static_cast<wope::f32>(oy + 7)},
                      {static_cast<wope::f32>(ox + 12), static_cast<wope::f32>(oy + 2)}, kWoodHi,
                      1);
        buf.set_pixel(ox + 9, oy + 6, kAcidYellow);
        buf.set_pixel(ox + 10, oy + 7, kAcidYellow);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 1: WeaponPistol — 80s chrome Miami 9mm pistol.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::WeaponPistol);
        buf.fill_rect(ox + 3, oy + 5, 10, 3, kSilver);     // chrome slide
        buf.fill_rect(ox + 3, oy + 5, 10, 1, kWhite);      // top glint
        buf.fill_rect(ox + 4, oy + 8, 8, 2, kSteelDark);   // lower frame
        buf.fill_rect(ox + 3, oy + 9, 3, 4, kSteelDark);   // grip
        buf.fill_rect(ox + 4, oy + 10, 1, 2, kNeonCyan);   // neon grip accent
        buf.set_pixel(ox + 7, oy + 10, kSteel);            // trigger guard
        buf.set_pixel(ox + 13, oy + 6, kNeonCyan);         // front sight dot
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 2: WeaponShotgun — 12G pump shotgun with wood stock & ribbed forend.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::WeaponShotgun);
        buf.fill_rect(ox + 1, oy + 8, 4, 3, kWoodBrown);   // stock
        buf.fill_rect(ox + 2, oy + 8, 2, 1, kWoodHi);
        buf.fill_rect(ox + 5, oy + 6, 4, 3, kSteelDark);   // receiver
        buf.fill_rect(ox + 6, oy + 7, 2, 1, kNeonPink);    // shell rack accent
        buf.fill_rect(ox + 8, oy + 6, 7, 2, kSilver);      // barrel
        buf.fill_rect(ox + 9, oy + 8, 4, 2, kWoodDark);    // ribbed pump
        buf.set_pixel(ox + 10, oy + 8, kSunsetOrange);
        buf.set_pixel(ox + 12, oy + 8, kSunsetOrange);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 3: WeaponGrenade — pineapple frag grenade with yellow safety pin ring.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::WeaponGrenade);
        buf.fill_circle(ox + 8, oy + 9, 4, kOliveDark);
        buf.fill_rect(ox + 6, oy + 7, 4, 4, kOlive);
        buf.set_pixel(ox + 6, oy + 7, kOliveHi);
        buf.set_pixel(ox + 9, oy + 8, kOliveHi);
        buf.set_pixel(ox + 7, oy + 10, kOliveHi);
        // Fuse cap & lever
        buf.fill_rect(ox + 7, oy + 4, 2, 2, kSteel);
        buf.fill_rect(ox + 9, oy + 4, 2, 4, kSilver);
        // Bright acid-yellow pin ring
        buf.stroke_rect(ox + 4, oy + 3, 3, 3, kAcidYellow);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 4: WeaponRocketLauncher — chunky RPG-87 pickup icon.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::WeaponRocketLauncher);
        buf.fill_rect(ox + 1, oy + 6, 2, 4, kSteelDark);   // exhaust bell
        buf.fill_rect(ox + 3, oy + 7, 9, 3, kOlive);       // tube
        buf.fill_rect(ox + 3, oy + 7, 9, 1, kOliveHi);
        buf.fill_rect(ox + 6, oy + 10, 2, 2, kSteelDark);  // grip
        buf.fill_rect(ox + 7, oy + 5, 2, 2, kAcidYellow);  // sight
        buf.fill_rect(ox + 12, oy + 6, 3, 4, kDangerRed);  // warhead
        buf.set_pixel(ox + 14, oy + 7, kWhite);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 5: RocketWarhead — flying boss rocket facing right with blazing thruster tail.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::RocketWarhead);
        // Thruster exhaust flame
        buf.fill_rect(ox + 1, oy + 6, 4, 4, kSunsetOrange);
        buf.fill_rect(ox + 2, oy + 7, 3, 2, kAcidYellow);
        buf.set_pixel(ox + 4, oy + 7, kWhite);
        // Stabilizer fins
        buf.fill_rect(ox + 5, oy + 5, 2, 6, kSteel);
        // Metallic rocket body
        buf.fill_rect(ox + 6, oy + 6, 5, 4, kSilver);
        buf.fill_rect(ox + 6, oy + 6, 5, 1, kWhite);
        // Red warhead nosecone
        buf.fill_rect(ox + 11, oy + 6, 3, 4, kDangerRed);
        buf.fill_rect(ox + 13, oy + 7, 2, 2, kNeonPink);
        buf.set_pixel(ox + 14, oy + 7, kWhite);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 6: BulletOrb — high-contrast neon tracer slug.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::BulletOrb);
        buf.fill_circle(ox + 8, oy + 8, 3, kSunsetOrange);
        buf.fill_rect(ox + 6, oy + 7, 5, 2, kAcidYellow);
        buf.fill_rect(ox + 8, oy + 7, 2, 2, kWhite);
        outline_cell(buf, ox, oy, 16, 16, kCrimsonDeep);
    }

    // 7: GrenadeLive — armed bouncing frag grenade with flashing red-yellow danger cap.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::GrenadeLive);
        buf.fill_circle(ox + 8, oy + 9, 4, kOliveDark);
        buf.fill_circle(ox + 8, oy + 9, 3, kOlive);
        buf.set_pixel(ox + 7, oy + 8, kOliveHi);
        buf.fill_rect(ox + 6, oy + 3, 4, 3, kDangerRed);
        buf.fill_rect(ox + 7, oy + 4, 2, 2, kAcidYellow);
        buf.set_pixel(ox + 7, oy + 2, kWhite);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // --- Row 1 (8..15): Environment Props & Interactive Objects ---

    // 8: PhoneBooth — iconic 80s neon Miami rotary payphone booth!
    {
        auto [ox, oy] = cell_origin(PropSpriteId::PhoneBooth);
        buf.fill_rect(ox + 2, oy + 1, 12, 14, kCyanDark);
        buf.fill_rect(ox + 3, oy + 2, 10, 12, kDeepViolet);
        // Glowing neon-pink "PHONE" header bar
        buf.fill_rect(ox + 2, oy + 1, 12, 3, kNeonPink);
        buf.fill_rect(ox + 4, oy + 2, 8, 1, kWhite);
        // Retro payphone unit & rotary dial inside
        buf.fill_rect(ox + 5, oy + 5, 6, 7, kSteel);
        buf.fill_rect(ox + 6, oy + 6, 4, 3, kInk);
        buf.fill_rect(ox + 7, oy + 7, 2, 2, kAcidYellow);  // rotary dial
        buf.fill_rect(ox + 4, oy + 6, 1, 5, kNeonCyan);    // handset receiver
        buf.set_pixel(ox + 6, oy + 10, kSilver);           // coin return
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 9: NeonSign — synthwave hot-pink & cyan neon wall marquee.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::NeonSign);
        buf.fill_rect(ox + 1, oy + 4, 14, 8, kPanelBg);
        buf.stroke_rect(ox + 1, oy + 4, 14, 8, kNeonCyan);
        buf.fill_rect(ox + 3, oy + 6, 10, 4, kPinkDark);
        buf.fill_rect(ox + 3, oy + 7, 10, 2, kNeonPink);
        buf.fill_rect(ox + 4, oy + 7, 3, 1, kWhite);
        buf.fill_rect(ox + 9, oy + 7, 3, 1, kAcidYellow);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 10: PalmTree — lush top-down Miami palm frond canopy!
    {
        auto [ox, oy] = cell_origin(PropSpriteId::PalmTree);
        // 8 radiating palm fronds
        buf.draw_line({static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 8)},
                      {static_cast<wope::f32>(ox + 2), static_cast<wope::f32>(oy + 3)}, kTealDark,
                      2);
        buf.draw_line({static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 8)},
                      {static_cast<wope::f32>(ox + 14), static_cast<wope::f32>(oy + 3)}, kTealDark,
                      2);
        buf.draw_line({static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 8)},
                      {static_cast<wope::f32>(ox + 2), static_cast<wope::f32>(oy + 13)}, kTealDark,
                      2);
        buf.draw_line({static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 8)},
                      {static_cast<wope::f32>(ox + 14), static_cast<wope::f32>(oy + 13)}, kTealDark,
                      2);
        buf.draw_line({static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 8)},
                      {static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 1)}, kPalmTeal,
                      2);
        buf.draw_line({static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 8)},
                      {static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 14)}, kPalmTeal,
                      2);
        buf.draw_line({static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 8)},
                      {static_cast<wope::f32>(ox + 1), static_cast<wope::f32>(oy + 8)}, kPalmTeal,
                      2);
        buf.draw_line({static_cast<wope::f32>(ox + 8), static_cast<wope::f32>(oy + 8)},
                      {static_cast<wope::f32>(ox + 14), static_cast<wope::f32>(oy + 8)}, kPalmTeal,
                      2);
        // Moonlit cyan-teal leaf tips
        buf.set_pixel(ox + 3, oy + 4, kTealLight);
        buf.set_pixel(ox + 12, oy + 4, kTealLight);
        buf.set_pixel(ox + 3, oy + 12, kTealLight);
        buf.set_pixel(ox + 12, oy + 12, kTealLight);
        buf.set_pixel(ox + 8, oy + 3, kNeonCyan);
        buf.set_pixel(ox + 12, oy + 8, kNeonCyan);
        // Coconut cluster center
        buf.fill_circle(ox + 8, oy + 8, 2, kWoodDark);
        buf.set_pixel(ox + 7, oy + 7, kWoodHi);
        buf.set_pixel(ox + 9, oy + 8, kWoodBrown);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 11: ClubTable — round neon-rimmed cocktail table with glowing drinks.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::ClubTable);
        buf.fill_circle(ox + 8, oy + 8, 6, kNeonPink);
        buf.fill_circle(ox + 8, oy + 8, 5, kDeepViolet);
        buf.fill_circle(ox + 8, oy + 8, 3, Color{46U, 24U, 80U, 255U});
        // Two retro neon cocktails
        buf.fill_rect(ox + 5, oy + 5, 2, 2, kNeonCyan);
        buf.set_pixel(ox + 5, oy + 5, kWhite);
        buf.fill_rect(ox + 9, oy + 9, 2, 2, kSunsetOrange);
        buf.set_pixel(ox + 10, oy + 9, kAcidYellow);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 12: SpeakerStack — heavy nightclub subwoofer cabinet with dual cones & EQ LEDs.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::SpeakerStack);
        buf.fill_rect(ox + 2, oy + 1, 12, 14, kConcreteDark);
        buf.stroke_rect(ox + 2, oy + 1, 12, 14, kSteel);
        buf.fill_circle(ox + 8, oy + 5, 2, kInk);
        buf.set_pixel(ox + 8, oy + 5, kSilver);
        buf.fill_circle(ox + 8, oy + 11, 3, kInk);
        buf.fill_circle(ox + 8, oy + 11, 1, kSteel);
        // Neon LED level strip on side
        buf.set_pixel(ox + 3, oy + 3, kNeonPink);
        buf.set_pixel(ox + 3, oy + 5, kNeonMagenta);
        buf.set_pixel(ox + 3, oy + 7, kNeonCyan);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 13: CrateProp — reinforced wooden cartel supply crate with gold stencil stripe.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::CrateProp);
        buf.fill_rect(ox + 2, oy + 2, 12, 12, kWoodBrown);
        buf.fill_rect(ox + 2, oy + 2, 12, 2, kWoodHi);
        buf.fill_rect(ox + 2, oy + 12, 12, 2, kWoodDark);
        buf.draw_line({static_cast<wope::f32>(ox + 3), static_cast<wope::f32>(oy + 3)},
                      {static_cast<wope::f32>(ox + 12), static_cast<wope::f32>(oy + 12)}, kWoodDark);
        buf.fill_rect(ox + 2, oy + 2, 2, 12, kSteelDark);
        buf.fill_rect(ox + 12, oy + 2, 2, 12, kSteelDark);
        buf.fill_rect(ox + 5, oy + 7, 6, 2, kAcidYellow);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 14: DoorClosedH — horizontal swing door panel spanning full 16px width.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::DoorClosedH);
        buf.fill_rect(ox + 0, oy + 5, 16, 6, kWoodDark);
        buf.fill_rect(ox + 1, oy + 6, 14, 4, kWoodBrown);
        buf.fill_rect(ox + 1, oy + 6, 14, 1, kWoodHi);
        // Hinge & brass/cyan handle
        buf.fill_rect(ox + 0, oy + 6, 2, 4, kSteel);
        buf.fill_rect(ox + 11, oy + 5, 3, 1, kAcidYellow);
        buf.fill_rect(ox + 11, oy + 10, 3, 1, kAcidYellow);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 15: DoorClosedV — vertical swing door panel spanning full 16px height.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::DoorClosedV);
        buf.fill_rect(ox + 5, oy + 0, 6, 16, kWoodDark);
        buf.fill_rect(ox + 6, oy + 1, 4, 14, kWoodBrown);
        buf.fill_rect(ox + 6, oy + 1, 1, 14, kWoodHi);
        // Hinge & brass/cyan handle
        buf.fill_rect(ox + 6, oy + 0, 4, 2, kSteel);
        buf.fill_rect(ox + 5, oy + 11, 1, 3, kAcidYellow);
        buf.fill_rect(ox + 10, oy + 11, 1, 3, kAcidYellow);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // --- Row 2 (16..23): Decals & Corpses ---

    // 16: BloodPoolA — organic glossy crimson blood pool.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::BloodPoolA);
        buf.fill_circle(ox + 7, oy + 8, 4, kBloodDark);
        buf.fill_circle(ox + 10, oy + 9, 3, kBloodDark);
        buf.fill_circle(ox + 7, oy + 8, 3, kBloodBright);
        buf.fill_rect(ox + 9, oy + 8, 3, 2, kBloodBright);
        buf.set_pixel(ox + 6, oy + 7, kDangerRed);
        buf.set_pixel(ox + 12, oy + 5, kBloodDark);
        buf.set_pixel(ox + 3, oy + 12, kBloodBright);
    }

    // 17: BloodPoolB — wide smeared arterial pool with satellite droplets.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::BloodPoolB);
        buf.fill_circle(ox + 6, oy + 7, 4, kCrimsonDeep);
        buf.fill_circle(ox + 10, oy + 10, 4, kBloodDark);
        buf.fill_circle(ox + 8, oy + 8, 3, kBloodBright);
        buf.fill_rect(ox + 5, oy + 7, 7, 3, kBloodBright);
        buf.set_pixel(ox + 7, oy + 7, kDangerRed);
        buf.set_pixel(ox + 2, oy + 5, kBloodDark);
        buf.set_pixel(ox + 13, oy + 6, kBloodBright);
        buf.set_pixel(ox + 4, oy + 13, kBloodDark);
    }

    // 18: BloodSplatter — directional high-velocity blood spray.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::BloodSplatter);
        buf.fill_circle(ox + 4, oy + 8, 2, kBloodBright);
        buf.draw_line({static_cast<wope::f32>(ox + 5), static_cast<wope::f32>(oy + 8)},
                      {static_cast<wope::f32>(ox + 11), static_cast<wope::f32>(oy + 6)},
                      kBloodBright);
        buf.draw_line({static_cast<wope::f32>(ox + 5), static_cast<wope::f32>(oy + 9)},
                      {static_cast<wope::f32>(ox + 13), static_cast<wope::f32>(oy + 10)},
                      kBloodDark);
        buf.set_pixel(ox + 13, oy + 5, kBloodBright);
        buf.set_pixel(ox + 14, oy + 11, kBloodDark);
        buf.set_pixel(ox + 9, oy + 12, kBloodBright);
        buf.set_pixel(ox + 11, oy + 4, kDangerRed);
    }

    // 19: ScorchMark — Bayer-dithered blast crater with smoldering embers (strictly 0/255 alpha).
    {
        auto [ox, oy] = cell_origin(PropSpriteId::ScorchMark);
        buf.fill_circle_bayer(ox + 8, oy + 8, 7, Color{34U, 28U, 44U, 255U}, 8U);
        buf.fill_circle_bayer(ox + 8, oy + 8, 5, kInk, 12U);
        buf.fill_circle(ox + 8, oy + 8, 3, kInk);
        buf.set_pixel(ox + 7, oy + 8, kSunsetOrange);
        buf.set_pixel(ox + 9, oy + 7, kDangerRed);
        buf.set_pixel(ox + 8, oy + 9, kAcidYellow);
    }

    // 20: GlassShards — scattered sparkling cyan & white shattered glass triangles.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::GlassShards);
        buf.fill_rect(ox + 3, oy + 4, 2, 2, kGlassCyan);
        buf.set_pixel(ox + 3, oy + 4, kWhite);
        buf.fill_rect(ox + 9, oy + 3, 3, 2, kNeonCyan);
        buf.set_pixel(ox + 10, oy + 3, kWhite);
        buf.fill_rect(ox + 6, oy + 8, 3, 2, kGlassCyan);
        buf.set_pixel(ox + 7, oy + 8, kWhite);
        buf.fill_rect(ox + 11, oy + 10, 2, 3, kCyanDark);
        buf.set_pixel(ox + 11, oy + 10, kGlassCyan);
        buf.fill_rect(ox + 3, oy + 11, 2, 2, kNeonCyan);
        buf.set_pixel(ox + 4, oy + 12, kWhite);
    }

    // 21: CorpseStandard — defeated mobster/thug slumped in crimson blood pool.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::CorpseStandard);
        buf.fill_circle(ox + 8, oy + 8, 6, kBloodDark);
        buf.fill_circle(ox + 9, oy + 7, 4, kBloodBright);
        // Crumpled white/teal body
        buf.fill_rect(ox + 3, oy + 6, 7, 4, kSuitShade);
        buf.fill_rect(ox + 4, oy + 7, 5, 2, kWhite);
        buf.fill_rect(ox + 2, oy + 4, 3, 2, kSteelDark);  // legs
        buf.fill_rect(ox + 2, oy + 10, 3, 2, kSteelDark);
        buf.fill_rect(ox + 10, oy + 7, 3, 3, kSkinShade);  // head
        buf.set_pixel(ox + 11, oy + 8, kBloodBright);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 22: CorpseEnforcer — defeated heavy shotgunner in dark armor & magenta pauldrons.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::CorpseEnforcer);
        buf.fill_circle(ox + 8, oy + 8, 6, kCrimsonDeep);
        buf.fill_circle(ox + 7, oy + 9, 4, kBloodBright);
        buf.fill_rect(ox + 3, oy + 5, 8, 6, kConcreteDark);
        buf.fill_rect(ox + 4, oy + 6, 6, 4, kSteelDark);
        buf.fill_rect(ox + 7, oy + 4, 3, 2, kNeonMagenta);
        buf.fill_rect(ox + 7, oy + 10, 3, 2, kNeonMagenta);
        buf.fill_rect(ox + 11, oy + 7, 3, 3, kSteel);
        buf.set_pixel(ox + 12, oy + 8, kDangerRed);
        outline_cell(buf, ox, oy, 16, 16);
    }

    // 23: CorpseBoss — fallen El Comandante in crimson/gold coat next to smoking launcher wreck.
    {
        auto [ox, oy] = cell_origin(PropSpriteId::CorpseBoss);
        buf.fill_circle(ox + 8, oy + 8, 7, kCrimsonDeep);
        buf.fill_circle(ox + 8, oy + 8, 5, kBloodBright);
        buf.fill_rect(ox + 2, oy + 4, 10, 8, kBloodDark);
        buf.fill_rect(ox + 4, oy + 5, 7, 6, kDangerRed);
        buf.fill_rect(ox + 5, oy + 3, 4, 2, kAcidYellow);  // gold pauldrons
        buf.fill_rect(ox + 5, oy + 11, 4, 2, kAcidYellow);
        buf.fill_rect(ox + 11, oy + 6, 3, 4, kSkinShade);
        buf.fill_rect(ox + 2, oy + 12, 9, 2, kOliveDark);  // broken RPG tube
        buf.set_pixel(ox + 10, oy + 12, kSunsetOrange);    // smoldering ember
        outline_cell(buf, ox, oy, 16, 16);
    }

    // --- Row 3 (24..31): Progressive 4-stage Bayer Cutout Smoke Puffs ---
    {
        auto [ox, oy] = cell_origin(PropSpriteId::SmokeGreyBase);
        buf.bake_smoke_puff_strip(ox, oy, static_cast<wope::i32>(kPropSpriteSize),
                                  Color{38U, 34U, 54U, 255U}, Color{102U, 98U, 128U, 255U},
                                  Color{198U, 194U, 224U, 255U});
    }
    {
        auto [ox, oy] = cell_origin(PropSpriteId::SmokeFireBase);
        buf.bake_smoke_puff_strip(ox, oy, static_cast<wope::i32>(kPropSpriteSize),
                                  Color{156U, 28U, 46U, 255U}, kSunsetOrange, kAcidYellow);
    }

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_car_sheet_rgba() {
    PixelBuffer buf(kCarSpriteWidth, kCarSpriteHeight, kTransparent);

    // Iconic 48x24 top-down 1980s white & neon-pink Miami wedge sports coupe (facing RIGHT +X).
    // Wheels slightly peeking on top & bottom edges
    buf.fill_rect(7, 2, 7, 2, kInk);
    buf.fill_rect(33, 2, 7, 2, kInk);
    buf.fill_rect(7, 20, 7, 2, kInk);
    buf.fill_rect(33, 20, 7, 2, kInk);

    // Sleek main coupe body (chamfered aerodynamic nose on right, wide rear deck on left)
    buf.fill_rect(3, 4, 41, 16, kSuitShade);
    buf.fill_rect(4, 5, 39, 14, kWhite);
    buf.fill_rect(44, 6, 2, 12, kWhite);
    buf.fill_rect(2, 5, 2, 14, kSilver);

    // Electric-cyan neon underglow accent strips along rocker panels
    buf.fill_rect(12, 3, 20, 1, kNeonCyan);
    buf.fill_rect(12, 20, 20, 1, kNeonCyan);

    // Bold 80s neon-pink twin racing stripes running hood-to-tail!
    buf.fill_rect(3, 9, 42, 2, kNeonPink);
    buf.fill_rect(3, 13, 42, 2, kNeonPink);
    buf.fill_rect(3, 11, 42, 2, kWarmCream);

    // Tinted deep-violet/cyan wraparound cockpit windshield & cabin roof
    buf.fill_rect(15, 6, 17, 12, kDeepViolet);
    buf.fill_rect(17, 7, 11, 10, kSilver);     // roof panel
    buf.fill_rect(18, 8, 9, 8, kWhite);
    buf.fill_rect(18, 10, 9, 4, kNeonPink);    // roof racing stripe
    // Front raked windshield glass (right side of cabin)
    buf.fill_rect(28, 6, 5, 12, kCyanDark);
    buf.draw_line({29.0F, 16.0F}, {32.0F, 7.0F}, kGlassCyan);
    buf.draw_line({30.0F, 16.0F}, {32.0F, 10.0F}, kWhite);
    // Rear engine louvers (iconic Countach/DeLorean black slats on left deck!)
    buf.fill_rect(6, 7, 9, 10, kConcreteDark);
    for (wope::i32 lx = 7; lx <= 13; lx += 2) {
        buf.fill_rect(lx, 7, 1, 10, kInk);
    }

    // Side mirrors
    buf.fill_rect(29, 3, 2, 2, kNeonPink);
    buf.fill_rect(29, 19, 2, 2, kNeonPink);

    // Front hood vents & bright pop-up headlights (right nose)
    buf.fill_rect(37, 8, 3, 2, kConcreteDark);
    buf.fill_rect(37, 14, 3, 2, kConcreteDark);
    buf.fill_rect(44, 6, 2, 3, kAcidYellow);
    buf.fill_rect(45, 7, 1, 2, kWhite);
    buf.fill_rect(44, 15, 2, 3, kAcidYellow);
    buf.fill_rect(45, 15, 1, 2, kWhite);

    // Glowing crimson rear tail light bar (left bumper)
    buf.fill_rect(2, 6, 2, 4, kDangerRed);
    buf.fill_rect(2, 14, 2, 4, kDangerRed);
    buf.set_pixel(2, 7, kSunsetOrange);
    buf.set_pixel(2, 16, kSunsetOrange);

    outline_cell(buf, 0, 0, static_cast<wope::i32>(kCarSpriteWidth),
                 static_cast<wope::i32>(kCarSpriteHeight));

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

std::vector<wope::u8> build_ui_icons_rgba() {
    PixelBuffer buf(kUiIconSheetWidth, kUiIconSheetHeight, kTransparent);

    auto draw_frame = [&](UiIconId id, Color border) -> wope::i32 {
        const wope::i32 ox = static_cast<wope::i32>(static_cast<wope::u32>(id) * kUiIconSize);
        buf.fill_rect(ox, 0, 12, 12, kPanelBg);
        buf.stroke_rect(ox, 0, 12, 12, border);
        // Chamfered transparent 1px corners for sleek retro HUD badge silhouette.
        buf.set_pixel(ox + 0, 0, kTransparent);
        buf.set_pixel(ox + 11, 0, kTransparent);
        buf.set_pixel(ox + 0, 11, kTransparent);
        buf.set_pixel(ox + 11, 11, kTransparent);
        return ox;
    };

    // 0: Unarmed (clenched fist)
    {
        const wope::i32 ox = draw_frame(UiIconId::Unarmed, kWarmCream);
        buf.fill_rect(ox + 3, 4, 6, 5, kSkin);
        buf.fill_rect(ox + 3, 4, 6, 2, kWarmCream);
        buf.set_pixel(ox + 4, 4, kSkinShade);
        buf.set_pixel(ox + 6, 4, kSkinShade);
        buf.set_pixel(ox + 8, 4, kSkinShade);
        buf.fill_rect(ox + 4, 8, 4, 2, kSkinShade);
    }

    // 1: Bat
    {
        const wope::i32 ox = draw_frame(UiIconId::Bat, kSunsetOrange);
        buf.draw_line({static_cast<wope::f32>(ox + 2), 9.0F},
                      {static_cast<wope::f32>(ox + 4), 7.0F}, kWhite, 1);
        buf.draw_line({static_cast<wope::f32>(ox + 4), 7.0F},
                      {static_cast<wope::f32>(ox + 9), 2.0F}, kWoodHi, 2);
        buf.set_pixel(ox + 7, 4, kAcidYellow);
    }

    // 2: Pistol
    {
        const wope::i32 ox = draw_frame(UiIconId::Pistol, kNeonCyan);
        buf.fill_rect(ox + 2, 3, 8, 2, kWhite);
        buf.fill_rect(ox + 3, 5, 6, 1, kSteel);
        buf.fill_rect(ox + 2, 6, 3, 4, kSilver);
        buf.set_pixel(ox + 3, 7, kNeonCyan);
        buf.set_pixel(ox + 5, 6, kSteel);
    }

    // 3: Shotgun
    {
        const wope::i32 ox = draw_frame(UiIconId::Shotgun, kNeonPink);
        buf.fill_rect(ox + 1, 6, 3, 3, kWoodBrown);
        buf.fill_rect(ox + 4, 4, 7, 2, kSilver);
        buf.fill_rect(ox + 5, 6, 4, 2, kSunsetOrange);
        buf.set_pixel(ox + 4, 5, kNeonPink);
    }

    // 4: Grenade
    {
        const wope::i32 ox = draw_frame(UiIconId::Grenade, kAcidYellow);
        buf.fill_circle(ox + 6, 7, 3, kOlive);
        buf.set_pixel(ox + 5, 6, kOliveHi);
        buf.fill_rect(ox + 5, 3, 2, 2, kSteel);
        buf.fill_rect(ox + 7, 2, 2, 2, kAcidYellow);
    }

    // 5: RocketLauncher
    {
        const wope::i32 ox = draw_frame(UiIconId::RocketLauncher, kDangerRed);
        buf.fill_rect(ox + 1, 4, 2, 4, kSteel);
        buf.fill_rect(ox + 3, 5, 5, 2, kOliveHi);
        buf.fill_rect(ox + 8, 4, 3, 4, kDangerRed);
        buf.set_pixel(ox + 10, 5, kAcidYellow);
    }

    // 6: Phone (retro handset)
    {
        const wope::i32 ox = draw_frame(UiIconId::Phone, kNeonMagenta);
        buf.fill_rect(ox + 2, 4, 8, 2, kNeonPink);
        buf.fill_rect(ox + 2, 5, 2, 3, kNeonPink);
        buf.fill_rect(ox + 8, 5, 2, 3, kNeonPink);
        buf.fill_rect(ox + 3, 4, 6, 1, kWhite);
        buf.fill_rect(ox + 5, 7, 2, 2, kAcidYellow);
    }

    // 7: Skull
    {
        const wope::i32 ox = draw_frame(UiIconId::Skull, kBloodBright);
        buf.fill_rect(ox + 3, 2, 6, 5, kWhite);
        buf.fill_rect(ox + 4, 7, 4, 3, kSilver);
        buf.set_pixel(ox + 4, 4, kInk);
        buf.set_pixel(ox + 7, 4, kInk);
        buf.set_pixel(ox + 4, 5, kDangerRed);
        buf.set_pixel(ox + 7, 5, kDangerRed);
        buf.set_pixel(ox + 5, 8, kInk);
        buf.set_pixel(ox + 6, 8, kInk);
    }

    return buf.take_sanitized(wope::TextureAlphaMode::Cutout);
}

FpcArtAtlas create_art_atlas(wope::Renderer& renderer) {
    FpcArtAtlas atlas{};

    const auto tileset_rgba = build_tileset_rgba();
    const auto actor_rgba = build_actor_sheet_rgba();
    const auto boss_rgba = build_boss_sheet_rgba();
    const auto props_rgba = build_props_sheet_rgba();
    const auto car_rgba = build_car_sheet_rgba();
    const auto icons_rgba = build_ui_icons_rgba();

    atlas.tileset = renderer.create_texture_rgba(kTilesetWidth, kTilesetHeight, tileset_rgba.data(),
                                                 wope::TextureAlphaMode::Opaque);
    atlas.actors = renderer.create_texture_rgba(kActorSheetWidth, kActorSheetHeight,
                                                actor_rgba.data(), wope::TextureAlphaMode::Cutout);
    atlas.boss = renderer.create_texture_rgba(kBossSheetWidth, kBossSheetHeight, boss_rgba.data(),
                                              wope::TextureAlphaMode::Cutout);
    atlas.props = renderer.create_texture_rgba(kPropSheetWidth, kPropSheetHeight, props_rgba.data(),
                                               wope::TextureAlphaMode::Cutout);
    atlas.car = renderer.create_texture_rgba(kCarSpriteWidth, kCarSpriteHeight, car_rgba.data(),
                                             wope::TextureAlphaMode::Cutout);
    atlas.icons = renderer.create_texture_rgba(kUiIconSheetWidth, kUiIconSheetHeight,
                                               icons_rgba.data(), wope::TextureAlphaMode::Cutout);

    if (!atlas.valid()) {
        destroy_art_atlas(renderer, atlas);
    }
    return atlas;
}

void destroy_art_atlas(wope::Renderer& renderer, FpcArtAtlas& atlas) noexcept {
    auto release = [&](wope::TextureHandle& handle) noexcept {
        if (handle.valid()) {
            renderer.destroy_texture(handle);
            handle = {};
        }
    };
    release(atlas.tileset);
    release(atlas.actors);
    release(atlas.boss);
    release(atlas.props);
    release(atlas.car);
    release(atlas.icons);
}

}  // namespace florida_phone_call
