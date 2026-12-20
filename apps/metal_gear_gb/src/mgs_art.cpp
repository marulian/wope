#include "mgs_art.hpp"

#include <algorithm>
#include <array>

namespace metal_gear {

namespace {

constexpr std::array<MgsPalette, 3> kPalettes = {{
    // 0: GBC Tactical (Ghost Babel inspired olive-slate & cool steel)
    MgsPalette{
        .name = "GBC TACTICAL",
        .bg = {16, 24, 22, 255},
        .floor_a = {88, 102, 92, 255},
        .floor_b = {74, 88, 79, 255},
        .wall_face = {60, 74, 70, 255},
        .wall_dark = {32, 42, 40, 255},
        .wall_top = {112, 128, 118, 255},
        .accent = {76, 212, 128, 255},
        .crate = {152, 120, 72, 255},
        .water = {44, 96, 124, 255},
        .suit_light = {112, 134, 152, 255},
        .suit_dark = {40, 52, 68, 255},
        .skin = {224, 184, 144, 255},
        .guard_light = {164, 168, 128, 255},
        .guard_dark = {64, 72, 52, 255},
        .radar_bg = {10, 34, 24, 255},
        .radar_fg = {82, 228, 136, 255},
        .alert_red = {228, 56, 48, 255},
        .caution_amber = {236, 188, 52, 255},
        .white = {236, 244, 236, 255},
        .black = {14, 18, 18, 255},
    },
    // 1: Shadow Moses Night (icy slate blue)
    MgsPalette{
        .name = "SHADOW MOSES",
        .bg = {12, 16, 28, 255},
        .floor_a = {76, 92, 116, 255},
        .floor_b = {62, 76, 98, 255},
        .wall_face = {48, 60, 82, 255},
        .wall_dark = {24, 32, 48, 255},
        .wall_top = {108, 128, 156, 255},
        .accent = {96, 212, 244, 255},
        .crate = {128, 108, 84, 255},
        .water = {36, 80, 144, 255},
        .suit_light = {132, 148, 168, 255},
        .suit_dark = {36, 44, 62, 255},
        .skin = {224, 188, 156, 255},
        .guard_light = {178, 188, 198, 255},
        .guard_dark = {64, 74, 88, 255},
        .radar_bg = {10, 22, 38, 255},
        .radar_fg = {92, 216, 248, 255},
        .alert_red = {236, 60, 56, 255},
        .caution_amber = {240, 196, 68, 255},
        .white = {236, 244, 252, 255},
        .black = {10, 14, 22, 255},
    },
    // 2: Classic DMG Green
    MgsPalette{
        .name = "DMG GREEN",
        .bg = {15, 56, 15, 255},
        .floor_a = {139, 172, 15, 255},
        .floor_b = {112, 148, 22, 255},
        .wall_face = {48, 98, 48, 255},
        .wall_dark = {15, 56, 15, 255},
        .wall_top = {155, 188, 15, 255},
        .accent = {155, 188, 15, 255},
        .crate = {80, 124, 34, 255},
        .water = {48, 98, 48, 255},
        .suit_light = {155, 188, 15, 255},
        .suit_dark = {15, 56, 15, 255},
        .skin = {155, 188, 15, 255},
        .guard_light = {139, 172, 15, 255},
        .guard_dark = {15, 56, 15, 255},
        .radar_bg = {15, 56, 15, 255},
        .radar_fg = {155, 188, 15, 255},
        .alert_red = {155, 188, 15, 255},
        .caution_amber = {139, 172, 15, 255},
        .white = {155, 188, 15, 255},
        .black = {15, 56, 15, 255},
    },
}};

void put_px(std::vector<wope::u8>& buf, wope::u32 buf_w, wope::u32 buf_h,
            wope::i32 x, wope::i32 y, wope::Color c) {
    if (x < 0 || y < 0 || static_cast<wope::u32>(x) >= buf_w ||
        static_cast<wope::u32>(y) >= buf_h) {
        return;
    }
    const wope::usize idx =
        (static_cast<wope::usize>(y) * static_cast<wope::usize>(buf_w) +
         static_cast<wope::usize>(x)) *
        4U;
    buf[idx + 0U] = c.r;
    buf[idx + 1U] = c.g;
    buf[idx + 2U] = c.b;
    buf[idx + 3U] = c.a;
}

void fill_rect(std::vector<wope::u8>& buf, wope::u32 buf_w, wope::u32 buf_h,
               wope::i32 x, wope::i32 y, wope::i32 w, wope::i32 h, wope::Color c) {
    for (wope::i32 py = y; py < y + h; ++py) {
        for (wope::i32 px = x; px < x + w; ++px) {
            put_px(buf, buf_w, buf_h, px, py, c);
        }
    }
}

void stroke_rect(std::vector<wope::u8>& buf, wope::u32 buf_w, wope::u32 buf_h,
                 wope::i32 x, wope::i32 y, wope::i32 w, wope::i32 h, wope::Color c) {
    for (wope::i32 px = x; px < x + w; ++px) {
        put_px(buf, buf_w, buf_h, px, y, c);
        put_px(buf, buf_w, buf_h, px, y + h - 1, c);
    }
    for (wope::i32 py = y; py < y + h; ++py) {
        put_px(buf, buf_w, buf_h, x, py, c);
        put_px(buf, buf_w, buf_h, x + w - 1, py, c);
    }
}

[[nodiscard]] wope::Color tint(wope::Color c, wope::i32 delta) noexcept {
    const auto clamp_u8 = [](wope::i32 v) -> wope::u8 {
        return static_cast<wope::u8>(std::clamp(v, 0, 255));
    };
    return wope::Color{clamp_u8(static_cast<wope::i32>(c.r) + delta),
                       clamp_u8(static_cast<wope::i32>(c.g) + delta),
                       clamp_u8(static_cast<wope::i32>(c.b) + delta), c.a};
}

void draw_base_tile(std::vector<wope::u8>& buf, TileId id, const MgsPalette& pal) {
    const wope::u32 tile_idx = static_cast<wope::u32>(id);
    const wope::i32 ox = static_cast<wope::i32>((tile_idx % kTilesetCols) * kTileSize);
    const wope::i32 oy = static_cast<wope::i32>((tile_idx / kTilesetCols) * kTileSize);
    const auto R = [&](wope::i32 x, wope::i32 y, wope::i32 w, wope::i32 h, wope::Color c) {
        fill_rect(buf, kTilesetWidth, kTilesetHeight, ox + x, oy + y, w, h, c);
    };
    const auto S = [&](wope::i32 x, wope::i32 y, wope::i32 w, wope::i32 h, wope::Color c) {
        stroke_rect(buf, kTilesetWidth, kTilesetHeight, ox + x, oy + y, w, h, c);
    };
    const auto P = [&](wope::i32 x, wope::i32 y, wope::Color c) {
        put_px(buf, kTilesetWidth, kTilesetHeight, ox + x, oy + y, c);
    };

    switch (id) {
        case TileId::Floor:
            R(0, 0, 16, 16, pal.floor_a);
            S(0, 0, 16, 16, tint(pal.floor_a, -10));
            P(2, 2, tint(pal.floor_a, -16));
            P(13, 2, tint(pal.floor_a, -16));
            P(2, 13, tint(pal.floor_a, -16));
            P(13, 13, tint(pal.floor_a, -16));
            break;

        case TileId::FloorAlt:
            R(0, 0, 16, 16, pal.floor_b);
            R(1, 1, 14, 14, tint(pal.floor_b, 4));
            S(0, 0, 16, 16, pal.wall_dark);
            R(3, 7, 10, 2, tint(pal.floor_b, -12));
            break;

        case TileId::Wall:
            R(0, 0, 16, 16, pal.wall_face);
            R(0, 0, 16, 4, pal.wall_top);
            R(0, 4, 16, 1, tint(pal.wall_top, 18));
            R(0, 12, 16, 4, pal.wall_dark);
            R(7, 5, 2, 7, tint(pal.wall_face, -14));
            R(1, 6, 4, 2, tint(pal.wall_face, 14));
            R(11, 6, 4, 2, tint(pal.wall_face, 14));
            P(1, 14, tint(pal.wall_dark, 18));
            P(14, 14, tint(pal.wall_dark, 18));
            break;

        case TileId::WallTop:
            R(0, 0, 16, 16, pal.wall_dark);
            R(1, 1, 14, 14, tint(pal.wall_dark, 10));
            R(2, 2, 12, 12, pal.wall_top);
            S(2, 2, 12, 12, tint(pal.wall_top, -16));
            break;

        case TileId::LowCrate:
            R(0, 0, 16, 16, pal.floor_a);
            R(1, 3, 14, 12, tint(pal.crate, -28));
            R(1, 1, 14, 9, pal.crate);
            S(1, 1, 14, 14, pal.black);
            R(2, 2, 12, 2, tint(pal.crate, 22));
            R(2, 6, 12, 1, tint(pal.crate, -20));
            for (wope::i32 i = 2; i < 14; ++i) {
                if (i < 10) {
                    P(i, i, tint(pal.crate, -24));
                }
            }
            R(2, 10, 12, 1, pal.black);
            break;

        case TileId::CrawlVent:
            R(0, 0, 16, 16, pal.wall_dark);
            R(2, 1, 12, 14, tint(pal.wall_dark, -10));
            for (wope::i32 y = 3; y < 14; y += 3) {
                R(2, y, 12, 1, pal.wall_face);
            }
            R(0, 0, 2, 16, pal.wall_top);
            R(14, 0, 2, 16, pal.wall_top);
            P(4, 2, pal.accent);
            P(11, 13, pal.accent);
            break;

        case TileId::MetalGrate:
            R(0, 0, 16, 16, pal.wall_dark);
            for (wope::i32 y = 0; y < 16; y += 4) {
                R(0, y, 16, 2, tint(pal.wall_top, 8));
            }
            for (wope::i32 x = 0; x < 16; x += 4) {
                R(x, 0, 1, 16, pal.wall_face);
            }
            S(0, 0, 16, 16, pal.black);
            break;

        case TileId::WaterPuddle:
            R(0, 0, 16, 16, pal.floor_b);
            R(2, 3, 12, 10, pal.water);
            R(1, 5, 14, 6, pal.water);
            R(4, 4, 5, 1, tint(pal.water, 40));
            R(7, 9, 4, 1, tint(pal.water, 40));
            P(3, 7, tint(pal.water, -24));
            break;

        case TileId::LockedDoor:
            R(0, 0, 16, 16, pal.wall_dark);
            R(1, 2, 14, 12, tint(pal.wall_face, 14));
            R(7, 2, 2, 12, pal.black);
            R(2, 4, 4, 2, pal.alert_red);
            R(10, 4, 4, 2, pal.alert_red);
            R(3, 9, 2, 3, pal.caution_amber);
            S(0, 0, 16, 16, pal.black);
            break;

        case TileId::OpenDoor:
            R(0, 0, 16, 16, pal.floor_b);
            R(0, 0, 3, 16, pal.wall_dark);
            R(13, 0, 3, 16, pal.wall_dark);
            R(1, 6, 1, 4, pal.accent);
            R(14, 6, 1, 4, pal.accent);
            break;

        case TileId::Elevator:
            R(0, 0, 16, 16, pal.wall_dark);
            R(1, 1, 14, 14, pal.accent);
            R(3, 3, 10, 10, pal.radar_bg);
            // Up chevron arrow
            R(7, 5, 2, 6, pal.accent);
            R(5, 7, 6, 1, pal.accent);
            R(6, 6, 4, 1, pal.accent);
            break;

        case TileId::HazardStripe:
            R(0, 0, 16, 16, pal.caution_amber);
            for (wope::i32 y = 0; y < 16; ++y) {
                for (wope::i32 x = 0; x < 16; ++x) {
                    if (((x + y) / 4) % 2 == 0) {
                        P(x, y, pal.black);
                    }
                }
            }
            break;

        case TileId::VentRoof:
            R(0, 0, 16, 16, pal.wall_top);
            S(0, 0, 16, 16, pal.wall_dark);
            R(2, 4, 12, 2, pal.wall_face);
            R(2, 8, 12, 2, pal.wall_face);
            R(2, 12, 12, 2, pal.wall_face);
            break;

        case TileId::WallCap:
            R(0, 0, 16, 16, pal.wall_dark);
            R(1, 1, 14, 14, pal.wall_face);
            break;

        case TileId::MetalGearDeck:
            R(0, 0, 16, 16, tint(pal.wall_face, -8));
            R(0, 0, 16, 1, pal.caution_amber);
            R(0, 15, 16, 1, pal.black);
            R(2, 4, 12, 8, tint(pal.wall_dark, 12));
            P(4, 6, pal.accent);
            P(11, 9, pal.alert_red);
            break;

        case TileId::MetalGearHull:
            R(0, 0, 16, 16, pal.wall_dark);
            R(1, 1, 14, 14, tint(pal.suit_dark, 14));
            R(2, 2, 12, 4, tint(pal.suit_light, -18));
            R(2, 9, 12, 5, tint(pal.suit_dark, -8));
            R(6, 6, 4, 2, pal.caution_amber);
            S(1, 1, 14, 14, pal.black);
            break;

        case TileId::Count:
            break;
    }
}

void draw_snake_standing(std::vector<wope::u8>& buf, wope::i32 col, wope::i32 row,
                         FacingDirection dir, const MgsPalette& pal) {
    const wope::i32 ox = col * static_cast<wope::i32>(kTileSize);
    const wope::i32 oy = row * static_cast<wope::i32>(kTileSize);
    const auto R = [&](wope::i32 x, wope::i32 y, wope::i32 w, wope::i32 h, wope::Color c) {
        fill_rect(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + x, oy + y, w, h, c);
    };
    const auto P = [&](wope::i32 x, wope::i32 y, wope::Color c) {
        put_px(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + x, oy + y, c);
    };
    const wope::i32 step = (col == 1) ? 1 : 0;

    // Hair/bandana + head
    R(5, 1, 6, 2, pal.suit_dark);  // hair/bandana top
    R(4, 2, 8, 1, pal.suit_light); // bandana ribbon
    if (dir == FacingDirection::Up) {
        R(5, 3, 6, 4, pal.suit_dark);
        P(3, 3, pal.suit_light);   // trailing bandana tail
        P(2, 4 + step, pal.suit_light);
    } else if (dir == FacingDirection::Down) {
        R(5, 3, 6, 4, pal.skin);
        P(6, 4, pal.black);
        P(9, 4, pal.black);
        P(12, 3, pal.suit_light);
    } else if (dir == FacingDirection::Left) {
        R(5, 3, 6, 4, pal.skin);
        R(8, 3, 3, 4, pal.suit_dark);
        P(6, 4, pal.black);
        P(12, 3, pal.suit_light);
        P(13, 4 + step, pal.suit_light);
    } else {
        R(5, 3, 6, 4, pal.skin);
        R(5, 3, 3, 4, pal.suit_dark);
        P(9, 4, pal.black);
        P(3, 3, pal.suit_light);
        P(2, 4 + step, pal.suit_light);
    }

    // Tactical sneaking suit torso
    R(4, 7, 8, 5, pal.suit_dark);
    R(5, 7, 6, 4, pal.suit_light);
    R(6, 8, 4, 2, pal.suit_dark);  // chest harness
    // Arms
    R(3, 7 + step, 1, 4, pal.suit_light);
    R(12, 8 - step, 1, 4, pal.suit_light);
    // Boots alternating for walk frame
    R(5, 12, 2, 3 - step, pal.black);
    R(9, 12 + step, 2, 3 - step, pal.black);
}

void draw_snake_crawling(std::vector<wope::u8>& buf, wope::i32 col, wope::i32 row,
                         FacingDirection dir, const MgsPalette& pal) {
    const wope::i32 ox = col * static_cast<wope::i32>(kTileSize);
    const wope::i32 oy = row * static_cast<wope::i32>(kTileSize);
    const auto R = [&](wope::i32 x, wope::i32 y, wope::i32 w, wope::i32 h, wope::Color c) {
        fill_rect(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + x, oy + y, w, h, c);
    };
    const auto P = [&](wope::i32 x, wope::i32 y, wope::Color c) {
        put_px(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + x, oy + y, c);
    };
    const wope::i32 wiggle = (col == 1) ? 1 : 0;

    if (dir == FacingDirection::Left || dir == FacingDirection::Right) {
        const bool right = (dir == FacingDirection::Right);
        // Flat prone body
        R(2, 9, 12, 4, pal.suit_dark);
        R(3, 9, 10, 2, pal.suit_light);
        if (right) {
            R(11, 7, 4, 4, pal.skin);
            R(11, 6, 4, 2, pal.suit_light);
            P(14, 8, pal.black);
            R(1, 11 + wiggle, 3, 2, pal.black);
        } else {
            R(1, 7, 4, 4, pal.skin);
            R(1, 6, 4, 2, pal.suit_light);
            P(1, 8, pal.black);
            R(12, 11 + wiggle, 3, 2, pal.black);
        }
    } else if (dir == FacingDirection::Down) {
        R(5, 3, 6, 8, pal.suit_dark);
        R(6, 4, 4, 5, pal.suit_light);
        R(4, 3 + wiggle, 2, 3, pal.black);
        R(10, 4 - wiggle, 2, 3, pal.black);
        R(5, 10, 6, 4, pal.skin);
        R(5, 9, 6, 2, pal.suit_light);
        P(6, 12, pal.black);
        P(9, 12, pal.black);
    } else {
        R(5, 5, 6, 8, pal.suit_dark);
        R(6, 6, 4, 5, pal.suit_light);
        R(4, 10 + wiggle, 2, 3, pal.black);
        R(10, 11 - wiggle, 2, 3, pal.black);
        R(5, 2, 6, 4, pal.suit_dark);
        R(5, 2, 6, 1, pal.suit_light);
    }
}

void draw_snake_wall_pressed(std::vector<wope::u8>& buf, wope::i32 col, wope::i32 row,
                             FacingDirection wall_dir, const MgsPalette& pal) {
    const wope::i32 ox = col * static_cast<wope::i32>(kTileSize);
    const wope::i32 oy = row * static_cast<wope::i32>(kTileSize);
    const auto R = [&](wope::i32 x, wope::i32 y, wope::i32 w, wope::i32 h, wope::Color c) {
        fill_rect(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + x, oy + y, w, h, c);
    };
    const auto P = [&](wope::i32 x, wope::i32 y, wope::Color c) {
        put_px(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + x, oy + y, c);
    };
    const wope::i32 slide = (col == 1) ? 1 : 0;

    // Snake flattens his back directly onto the wall side with arms spread out.
    if (wall_dir == FacingDirection::Up) {
        R(5, 1, 6, 4, pal.skin);
        R(4, 1, 8, 1, pal.suit_light);
        P(6, 3, pal.black);
        P(9, 3, pal.black);
        R(3, 5, 10, 5, pal.suit_dark);
        R(4, 5, 8, 4, pal.suit_light);
        R(1, 5, 2, 2, pal.skin);   // left hand flat on wall
        R(13, 5, 2, 2, pal.skin);  // right hand flat on wall
        R(5 + slide, 10, 2, 3, pal.black);
        R(9 - slide, 10, 2, 3, pal.black);
    } else if (wall_dir == FacingDirection::Down) {
        R(5, 10, 6, 4, pal.suit_dark);
        R(4, 10, 8, 1, pal.suit_light);
        R(3, 5, 10, 5, pal.suit_dark);
        R(4, 6, 8, 4, pal.suit_light);
        R(1, 8, 2, 2, pal.skin);
        R(13, 8, 2, 2, pal.skin);
        R(5 + slide, 3, 2, 2, pal.black);
        R(9 - slide, 3, 2, 2, pal.black);
    } else if (wall_dir == FacingDirection::Left) {
        R(1, 3, 4, 4, pal.skin);
        R(1, 2, 4, 1, pal.suit_light);
        P(4, 4, pal.black);
        R(1, 7, 5, 5, pal.suit_dark);
        R(2, 7, 4, 5, pal.suit_light);
        R(1, 1 + slide, 2, 2, pal.skin);
        R(1, 12 - slide, 2, 2, pal.skin);
        R(4, 12, 3, 3, pal.black);
    } else {
        R(11, 3, 4, 4, pal.skin);
        R(11, 2, 4, 1, pal.suit_light);
        P(11, 4, pal.black);
        R(10, 7, 5, 5, pal.suit_dark);
        R(10, 7, 4, 5, pal.suit_light);
        R(13, 1 + slide, 2, 2, pal.skin);
        R(13, 12 - slide, 2, 2, pal.skin);
        R(9, 12, 3, 3, pal.black);
    }
}

void draw_snake_action(std::vector<wope::u8>& buf, wope::i32 col, wope::i32 row,
                       FacingDirection dir, const MgsPalette& pal) {
    draw_snake_standing(buf, col, row, dir, pal);
    const wope::i32 ox = col * static_cast<wope::i32>(kTileSize);
    const wope::i32 oy = row * static_cast<wope::i32>(kTileSize);
    const auto R = [&](wope::i32 x, wope::i32 y, wope::i32 w, wope::i32 h, wope::Color c) {
        fill_rect(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + x, oy + y, w, h, c);
    };
    // Extended fist / knock glint
    const wope::Color fist = (col == 1) ? pal.white : pal.skin;
    switch (dir) {
        case FacingDirection::Down:
            R(6, 11, 4, 4, fist);
            break;
        case FacingDirection::Up:
            R(6, 0, 4, 4, fist);
            break;
        case FacingDirection::Left:
            R(0, 7, 4, 4, fist);
            break;
        case FacingDirection::Right:
            R(12, 7, 4, 4, fist);
            break;
    }
}

void draw_guard_frame(std::vector<wope::u8>& buf, wope::i32 col, wope::i32 row,
                      const MgsPalette& pal) {
    const wope::i32 ox = col * static_cast<wope::i32>(kTileSize);
    const wope::i32 oy = row * static_cast<wope::i32>(kTileSize);
    const auto R = [&](wope::i32 x, wope::i32 y, wope::i32 w, wope::i32 h, wope::Color c) {
        fill_rect(buf, kGuardSheetWidth, kGuardSheetHeight, ox + x, oy + y, w, h, c);
    };
    const auto P = [&](wope::i32 x, wope::i32 y, wope::Color c) {
        put_px(buf, kGuardSheetWidth, kGuardSheetHeight, ox + x, oy + y, c);
    };

    if (row == 4) {
        // Stunned / sleeping guard lying flat on floor
        R(2, 9, 12, 4, pal.guard_dark);
        R(3, 9, 10, 2, pal.guard_light);
        R(1, 8, 4, 4, pal.skin);
        R(1, 7, 4, 2, pal.guard_dark);
        return;
    }

    const wope::i32 step = (col == 1) ? 1 : 0;
    // Helmet
    R(4, 1, 8, 3, pal.guard_dark);
    R(5, 2, 6, 1, pal.guard_light);
    if (row == 1) {
        R(5, 4, 6, 3, pal.guard_dark);
    } else if (row == 0) {
        R(5, 4, 6, 3, pal.skin);
        P(6, 5, pal.black);
        P(9, 5, pal.black);
    } else if (row == 2) {
        R(5, 4, 6, 3, pal.skin);
        P(6, 5, pal.black);
        R(1, 8, 4, 2, pal.black);  // rifle pointing left
    } else {
        R(5, 4, 6, 3, pal.skin);
        P(9, 5, pal.black);
        R(11, 8, 4, 2, pal.black); // rifle pointing right
    }

    // Uniform body
    R(4, 7, 8, 5, pal.guard_dark);
    R(5, 7, 6, 4, pal.guard_light);
    R(5, 12, 2, 3 - step, pal.black);
    R(9, 12 + step, 2, 3 - step, pal.black);
}

void draw_icon(std::vector<wope::u8>& buf, IconId id, const std::array<const char*, 8>& art,
               wope::Color primary, wope::Color secondary, wope::Color outline) {
    const wope::i32 ox = static_cast<wope::i32>(static_cast<wope::u32>(id) * kIconSize);
    for (wope::i32 y = 0; y < 8; ++y) {
        const char* row = art[static_cast<wope::usize>(y)];
        for (wope::i32 x = 0; x < 8; ++x) {
            wope::Color c{0, 0, 0, 0};
            if (row[x] == '#') {
                c = primary;
            } else if (row[x] == '+') {
                c = secondary;
            } else if (row[x] == 'o') {
                c = outline;
            }
            put_px(buf, kIconSheetWidth, kIconSheetHeight, ox + x, y, c);
        }
    }
}

}  // namespace

const std::array<MgsPalette, 3>& get_palettes() noexcept {
    return kPalettes;
}

std::vector<wope::u8> build_base_tileset_rgba(const MgsPalette& pal) {
    std::vector<wope::u8> buf(static_cast<wope::usize>(kTilesetWidth * kTilesetHeight * 4U), 0U);
    for (wope::u16 i = 0U; i < static_cast<wope::u16>(TileId::Count); ++i) {
        draw_base_tile(buf, static_cast<TileId>(i), pal);
    }
    return buf;
}

std::vector<wope::u8> build_fg_tileset_rgba(const MgsPalette& pal) {
    std::vector<wope::u8> buf(static_cast<wope::usize>(kTilesetWidth * kTilesetHeight * 4U), 0U);
    // Tile 0 stays transparent; VentRoof and WallCap draw as overhead foreground tiles.
    draw_base_tile(buf, TileId::VentRoof, pal);
    draw_base_tile(buf, TileId::WallCap, pal);
    return buf;
}

std::vector<wope::u8> build_snake_sheet_rgba(const MgsPalette& pal) {
    std::vector<wope::u8> buf(static_cast<wope::usize>(kSnakeSheetWidth * kSnakeSheetHeight * 4U),
                              0U);
    for (wope::i32 d = 0; d < 4; ++d) {
        const auto dir = static_cast<FacingDirection>(d);
        for (wope::i32 c = 0; c < 2; ++c) {
            draw_snake_standing(buf, c, d, dir, pal);
            draw_snake_crawling(buf, c, 4 + d, dir, pal);
            draw_snake_wall_pressed(buf, c, 8 + d, dir, pal);
            draw_snake_action(buf, c, 12 + d, dir, pal);
        }
    }

    // Row 16: Cardboard Box (col 0 stationary, col 1 shuffling with boots visible).
    for (wope::i32 c = 0; c < 2; ++c) {
        const wope::i32 ox = c * static_cast<wope::i32>(kTileSize);
        const wope::i32 oy = 16 * static_cast<wope::i32>(kTileSize);
        const wope::i32 lift = (c == 1) ? -2 : 0;
        fill_rect(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + 2, oy + 3 + lift, 12, 10,
                  pal.crate);
        fill_rect(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + 2, oy + 3 + lift, 12, 3,
                  tint(pal.crate, 20));
        stroke_rect(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + 2, oy + 3 + lift, 12, 10,
                    pal.black);
        fill_rect(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + 7, oy + 4 + lift, 2, 8,
                  tint(pal.crate, -26));
        if (c == 1) {
            fill_rect(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + 4, oy + 12, 3, 3, pal.black);
            fill_rect(buf, kSnakeSheetWidth, kSnakeSheetHeight, ox + 9, oy + 13, 3, 2, pal.black);
        }
    }
    return buf;
}

std::vector<wope::u8> build_guard_sheet_rgba(const MgsPalette& pal) {
    std::vector<wope::u8> buf(static_cast<wope::usize>(kGuardSheetWidth * kGuardSheetHeight * 4U),
                              0U);
    for (wope::i32 r = 0; r < 5; ++r) {
        for (wope::i32 c = 0; c < 2; ++c) {
            draw_guard_frame(buf, c, r, pal);
        }
    }
    return buf;
}

std::vector<wope::u8> build_camera_sheet_rgba(const MgsPalette& pal) {
    std::vector<wope::u8> buf(static_cast<wope::usize>(kCameraSheetWidth * kCameraSheetHeight * 4U),
                              0U);
    for (wope::i32 c = 0; c < 2; ++c) {
        const wope::i32 ox = c * static_cast<wope::i32>(kTileSize);
        fill_rect(buf, kCameraSheetWidth, kCameraSheetHeight, ox + 4, 4, 8, 8, pal.wall_top);
        stroke_rect(buf, kCameraSheetWidth, kCameraSheetHeight, ox + 4, 4, 8, 8, pal.black);
        fill_rect(buf, kCameraSheetWidth, kCameraSheetHeight, ox + 6, 6, 4, 4,
                  c == 0 ? pal.alert_red : pal.wall_dark);
        fill_rect(buf, kCameraSheetWidth, kCameraSheetHeight, ox + 7, 1, 2, 3, pal.black);
    }
    return buf;
}

std::vector<wope::u8> build_icon_sheet_rgba(const MgsPalette& pal) {
    std::vector<wope::u8> buf(static_cast<wope::usize>(kIconSheetWidth * kIconSheetHeight * 4U),
                              0U);
    draw_icon(buf, IconId::Exclamation,
              {
                  "  o##o  ",
                  "  o##o  ",
                  "  o##o  ",
                  "  o##o  ",
                  "  o##o  ",
                  "   oo   ",
                  "  o##o  ",
                  "   oo   ",
              },
              pal.alert_red, pal.white, pal.black);

    draw_icon(buf, IconId::Question,
              {
                  " o####o ",
                  "o#o  o#o",
                  "    o#o ",
                  "   o#o  ",
                  "   o#o  ",
                  "   oo   ",
                  "   o#o  ",
                  "   oo   ",
              },
              pal.caution_amber, pal.white, pal.black);

    draw_icon(buf, IconId::SleepZ,
              {
                  " o####o ",
                  "    o#o ",
                  "   o#o  ",
                  "  o#o   ",
                  " o#o    ",
                  " o####o ",
                  "        ",
                  "        ",
              },
              pal.accent, pal.white, pal.black);

    draw_icon(buf, IconId::Keycard,
              {
                  "        ",
                  "ooooooo ",
                  "o#####o ",
                  "o#+++## ",
                  "o#++++o ",
                  "o#####o ",
                  "ooooooo ",
                  "        ",
              },
              pal.white, pal.accent, pal.black);

    draw_icon(buf, IconId::Ration,
              {
                  " oooooo ",
                  "o######o",
                  "o#+###+o",
                  "o#++++#o",
                  "o######o",
                  "o#++++#o",
                  "o######o",
                  " oooooo ",
              },
              pal.caution_amber, pal.black, pal.black);

    draw_icon(buf, IconId::Socom,
              {
                  "        ",
                  "        ",
                  "oooooooo",
                  "o######o",
                  "ooo##ooo",
                  "  o#o   ",
                  "  ooo   ",
                  "        ",
              },
              pal.suit_light, pal.white, pal.black);

    draw_icon(buf, IconId::Box,
              {
                  " oooooo ",
                  "o##++##o",
                  "o##++##o",
                  "o######o",
                  "o######o",
                  "o######o",
                  " oooooo ",
                  "        ",
              },
              pal.crate, pal.black, pal.black);

    draw_icon(buf, IconId::Bullet,
              {
                  "        ",
                  "        ",
                  "  oooo  ",
                  " o####o ",
                  " o#++#o ",
                  "  oooo  ",
                  "        ",
                  "        ",
              },
              pal.caution_amber, pal.white, pal.black);

    return buf;
}

}  // namespace metal_gear
