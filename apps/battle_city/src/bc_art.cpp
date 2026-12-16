#include "bc_art.hpp"

#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>

#include "wope/renderer/renderer.hpp"

namespace battle_city {

namespace {

constexpr wope::Color kTransparent{0, 0, 0, 0};
constexpr wope::Color kBrick{180, 68, 28, 255};
constexpr wope::Color kBrickDark{112, 36, 12, 255};
constexpr wope::Color kMortar{128, 128, 128, 255};
constexpr wope::Color kSteelLight{236, 236, 236, 255};
constexpr wope::Color kSteelMid{168, 168, 168, 255};
constexpr wope::Color kSteelDark{96, 96, 96, 255};
constexpr wope::Color kWater{36, 68, 200, 255};
constexpr wope::Color kWaterFoam{156, 212, 252, 255};
constexpr wope::Color kIceLight{220, 236, 248, 255};
constexpr wope::Color kIceMid{168, 196, 224, 255};
constexpr wope::Color kForestLight{140, 212, 48, 255};
constexpr wope::Color kForestDark{32, 116, 24, 255};

void plot_rgba(std::vector<wope::u8>& buf, wope::u32 buf_w, wope::u32 x, wope::u32 y,
               wope::Color c) {
    const wope::usize idx = (static_cast<wope::usize>(y) * static_cast<wope::usize>(buf_w) +
                             static_cast<wope::usize>(x)) *
                            4U;
    if (idx + 3U >= buf.size()) {
        return;
    }
    buf[idx] = c.r;
    buf[idx + 1U] = c.g;
    buf[idx + 2U] = c.b;
    buf[idx + 3U] = c.a;
}

struct TankPalette {
    wope::Color highlight;
    wope::Color primary;
    wope::Color shadow;
    wope::Color tread;
};

[[nodiscard]] constexpr std::array<TankPalette, kTankSheetRows> get_tank_palettes() noexcept {
    return {{
        {kNesGoldLight, kNesGold, kNesGoldDark, kNesSilverDark},           // 0: P1 Gold
        {kNesWhite, kNesSilver, kNesSilverDark, {72, 72, 72, 255}},        // 1: Basic Silver
        {{180, 236, 252, 255}, kNesCyan, kNesCyanDark, kNesSilverDark},    // 2: Fast Cyan
        {kNesOrange, kNesRed, kNesRedDark, kNesSilverDark},                // 3: Power Red
        {{168, 244, 164, 255}, kNesGreen, kNesGreenDark, kNesSilverDark},  // 4: Armor Green
        {kNesGoldLight, kNesGold, kNesGoldDark, kNesSilverDark},           // 5: Armor Yellow
        {kNesGoldLight, kNesRed, kNesGoldDark, kNesWhite},                 // 6: Bonus Flash
        {{168, 244, 164, 255}, kNesGreen, kNesGreenDark, kNesSilverDark},  // 7: P2 Green
        {{180, 236, 252, 255}, kNesCyan, kNesCyanDark, kNesSilverDark},    // 8: P3 Cyan
        {{252, 180, 224, 255}, {216, 72, 168, 255}, {140, 32, 104, 255}, kNesSilverDark}, // 9: P4 Coral
    }};
}

// Draws one 16x16 tank facing Up; caller rotates coordinates for Down/Left/Right.
void blit_tank_cell(std::vector<wope::u8>& buf, wope::u32 buf_w, wope::u32 cell_x,
                    wope::u32 cell_y, Direction dir, wope::u32 frame, TankKind kind_shape,
                    const TankPalette& pal) {
    static constexpr std::array<const char*, 16> kBaseMask = {
        "       BB       ",
        "       BB       ",
        " TTTTT BB TTTTT ",
        " TtTtT BB TtTtT ",
        " THHHHBBBBHHHHT ",
        " TtPPPPPPPPPPtT ",
        " THPTTTTTTTTPHT ",
        " TtPTTHHHHTTPtT ",
        " THPPTHbbHTPPHT ",
        " TtPPTHbbHTPPtT ",
        " THPPTTTTTTPPHT ",
        " TtPPPPPPPPPPtT ",
        " TSSSSPPPPSSSST ",
        " TtTtSSSSSStTtT ",
        " TTTTT    TTTTT ",
        "                ",
    };

    for (int py = 0; py < 16; ++py) {
        for (int px = 0; px < 16; ++px) {
            // Map screen pixel (px, py) back to canonical Up-facing template (ux, uy).
            int ux = px;
            int uy = py;
            switch (dir) {
                case Direction::Up:
                    break;
                case Direction::Down:
                    ux = 15 - px;
                    uy = 15 - py;
                    break;
                case Direction::Left:
                    ux = 15 - py;
                    uy = px;
                    break;
                case Direction::Right:
                    ux = py;
                    uy = 15 - px;
                    break;
            }

            char ch = kBaseMask[static_cast<wope::usize>(uy)][static_cast<wope::usize>(ux)];

            // Archetype silhouette tweaks for clear visual identity.
            if (kind_shape == TankKind::Fast && uy >= 12 && uy <= 14 && (ux <= 2 || ux >= 13)) {
                ch = 'H';
            } else if (kind_shape == TankKind::Power && (uy == 0 || uy == 1) && (ux == 7 || ux == 8)) {
                ch = 'H';
            } else if (kind_shape == TankKind::Armor && uy >= 5 && uy <= 11 &&
                       (ux == 3 || ux == 12)) {
                ch = 'S';
            }

            wope::Color out = kTransparent;
            switch (ch) {
                case 'B':
                    out = (ux == 7) ? pal.highlight : pal.primary;
                    break;
                case 'T':
                    out = ((uy + static_cast<int>(frame)) % 2 == 0) ? pal.primary : pal.tread;
                    break;
                case 't':
                    out = ((uy + static_cast<int>(frame)) % 2 == 0) ? pal.tread : pal.shadow;
                    break;
                case 'H':
                    out = pal.highlight;
                    break;
                case 'P':
                    out = pal.primary;
                    break;
                case 'S':
                    out = pal.shadow;
                    break;
                case 'b':
                    out = pal.shadow;
                    break;
                default:
                    out = kTransparent;
                    break;
            }

            plot_rgba(buf, buf_w, cell_x * kTankSize + static_cast<wope::u32>(px),
                      cell_y * kTankSize + static_cast<wope::u32>(py), out);
        }
    }
}

void blit_8x8_pattern(std::vector<wope::u8>& buf, wope::u32 buf_w, wope::u32 tile_x,
                      const std::array<const char*, 8>& rows, wope::Color c0, wope::Color c1,
                      wope::Color c2, wope::Color c3) {
    for (wope::u32 y = 0U; y < 8U; ++y) {
        const char* row = rows[y];
        for (wope::u32 x = 0U; x < 8U; ++x) {
            wope::Color c = c0;
            switch (row[x]) {
                case '1':
                    c = c1;
                    break;
                case '2':
                    c = c2;
                    break;
                case '3':
                    c = c3;
                    break;
                default:
                    c = c0;
                    break;
            }
            plot_rgba(buf, buf_w, tile_x * kSubTileSize + x, y, c);
        }
    }
}

void blit_16x16_chars(std::vector<wope::u8>& buf, wope::u32 buf_w, wope::u32 cell_x,
                      const std::array<const char*, 16>& rows,
                      wope::Color (*mapper)(char ch)) {
    for (wope::u32 y = 0U; y < 16U; ++y) {
        for (wope::u32 x = 0U; x < 16U; ++x) {
            plot_rgba(buf, buf_w, cell_x * 16U + x, y, mapper(rows[y][x]));
        }
    }
}

[[nodiscard]] std::array<wope::u8, 7> glyph_5x7(char ch) noexcept {
    switch (ch) {
        case '0': return {{0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}};
        case '1': return {{0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}};
        case '2': return {{0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}};
        case '3': return {{0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}};
        case '4': return {{0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}};
        case '5': return {{0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}};
        case '6': return {{0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}};
        case '7': return {{0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}};
        case '8': return {{0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}};
        case '9': return {{0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}};
        case 'A': return {{0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}};
        case 'B': return {{0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}};
        case 'C': return {{0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}};
        case 'D': return {{0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}};
        case 'E': return {{0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}};
        case 'F': return {{0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}};
        case 'G': return {{0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}};
        case 'H': return {{0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}};
        case 'I': return {{0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}};
        case 'J': return {{0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}};
        case 'K': return {{0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}};
        case 'L': return {{0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}};
        case 'M': return {{0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}};
        case 'N': return {{0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}};
        case 'O': return {{0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}};
        case 'P': return {{0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}};
        case 'Q': return {{0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}};
        case 'R': return {{0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}};
        case 'S': return {{0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}};
        case 'T': return {{0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}};
        case 'U': return {{0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}};
        case 'V': return {{0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}};
        case 'W': return {{0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}};
        case 'X': return {{0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}};
        case 'Y': return {{0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}};
        case 'Z': return {{0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}};
        case ':': return {{0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00}};
        case '-': return {{0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}};
        case '!': return {{0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}};
        case '/': return {{0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10}};
        case '+': return {{0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}};
        default:  return {{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}};
    }
}

}  // namespace

std::vector<wope::u8> build_tileset_rgba() {
    std::vector<wope::u8> px(static_cast<wope::usize>(kTilesetWidth) * kTilesetHeight * 4U, 0U);

    // 0: Empty (black)
    static constexpr std::array<const char*, 8> kEmpty = {
        "00000000", "00000000", "00000000", "00000000",
        "00000000", "00000000", "00000000", "00000000",
    };
    // 1: Brick
    static constexpr std::array<const char*, 8> kBrickTile = {
        "33333333", "11231112", "11231112", "33333333",
        "12311123", "12311123", "33333333", "22232223",
    };
    // 2: Steel
    static constexpr std::array<const char*, 8> kSteelTile = {
        "11111113", "11111133", "11222233", "11222233",
        "11222233", "11222233", "13333333", "33333333",
    };
    // 3: Water
    static constexpr std::array<const char*, 8> kWaterTile = {
        "00011000", "00000001", "01100000", "00000110",
        "00000000", "00110000", "00000011", "10000000",
    };
    // 4: Ice
    static constexpr std::array<const char*, 8> kIceTile = {
        "00100010", "01000100", "10001000", "00010001",
        "00100010", "01000100", "10001000", "00000000",
    };

    blit_8x8_pattern(px, kTilesetWidth, 0U, kEmpty, kNesBlack, kNesBlack, kNesBlack, kNesBlack);
    blit_8x8_pattern(px, kTilesetWidth, 1U, kBrickTile, kNesBlack, kBrick, kBrickDark, kMortar);
    blit_8x8_pattern(px, kTilesetWidth, 2U, kSteelTile, kNesBlack, kSteelLight, kSteelMid, kSteelDark);
    blit_8x8_pattern(px, kTilesetWidth, 3U, kWaterTile, kWater, kWaterFoam, kWater, kWaterFoam);
    blit_8x8_pattern(px, kTilesetWidth, 4U, kIceTile, kIceMid, kIceLight, kIceMid, kIceLight);
    blit_8x8_pattern(px, kTilesetWidth, 5U, kEmpty, kNesBlack, kNesBlack, kNesBlack, kNesBlack);

    return px;
}

std::vector<wope::u8> build_forest_tile_rgba() {
    std::vector<wope::u8> px(static_cast<wope::usize>(kSubTileSize) * kSubTileSize * 4U, 0U);
    static constexpr std::array<const char*, 8> kForest = {
        " 11  11 ", "12111211", "11211121", " 112211 ",
        "12111121", "11122112", " 211121 ", "  2  2  ",
    };
    for (wope::u32 y = 0U; y < 8U; ++y) {
        for (wope::u32 x = 0U; x < 8U; ++x) {
            const char ch = kForest[y][x];
            const wope::Color c = (ch == '1') ? kForestLight
                                  : (ch == '2' ? kForestDark : kTransparent);
            plot_rgba(px, kSubTileSize, x, y, c);
        }
    }
    return px;
}

std::vector<wope::u8> build_tank_sheet_rgba() {
    std::vector<wope::u8> px(static_cast<wope::usize>(kTankSheetWidth) * kTankSheetHeight * 4U, 0U);
    const auto palettes = get_tank_palettes();

    static constexpr std::array<TankKind, kTankSheetRows> kShapes = {
        TankKind::Player, TankKind::Basic,  TankKind::Fast,   TankKind::Power,
        TankKind::Armor,  TankKind::Armor,  TankKind::Power,  TankKind::Player,
        TankKind::Player, TankKind::Player,
    };

    for (wope::u32 row = 0U; row < kTankSheetRows; ++row) {
        for (wope::u32 d = 0U; d < 4U; ++d) {
            const Direction dir = static_cast<Direction>(d);
            for (wope::u32 f = 0U; f < 2U; ++f) {
                const wope::u32 col = d * 2U + f;
                blit_tank_cell(px, kTankSheetWidth, col, row, dir, f, kShapes[row], palettes[row]);
            }
        }
    }
    return px;
}

std::vector<wope::u8> build_eagle_sheet_rgba() {
    std::vector<wope::u8> px(static_cast<wope::usize>(kEagleSheetWidth) * kEagleSheetHeight * 4U, 0U);

    static constexpr std::array<const char*, 16> kEagleAlive = {
        "      WWWW      ",
        "     WGGGGW     ",
        "    WGGWWGGW    ",
        " WW WGWBBWGW WW ",
        "WGGWWGGGGGGWWGGW",
        "WGGGWWGGGGWWGGGW",
        "WGGGGGGGGGGGGGGW",
        " WGGGWGGGGWGGGW ",
        "  WGGWGGGGWGGW  ",
        "   WGGGGGGGGW   ",
        "    WGGWWGGW    ",
        "    WGW  WGW    ",
        "   WWGW  WGWW   ",
        "  WGGGW  WGGGW  ",
        " WWWWWW  WWWWWW ",
        "                ",
    };

    static constexpr std::array<const char*, 16> kEagleDead = {
        "                ",
        "   W        W   ",
        "  WSS      SSW  ",
        "   W S    S W   ",
        "     S WW S     ",
        "  S  WSSSW   S  ",
        "   SSWSSSWSS    ",
        " S  WSSSSSW  S  ",
        "  WSSSSSSSSSSW  ",
        " WSSWSSSSSWSSSW ",
        "WSWWWWSSSSWWWWSW",
        "WSSSWWSSSSWWSSSW",
        "WSSSSSSSSSSSSSSW",
        " WSSSWWWWWWWSSW ",
        "WWWWWWWWWWWWWWWW",
        "                ",
    };

    const auto map_eagle = [](char ch) -> wope::Color {
        switch (ch) {
            case 'W': return kNesWhite;
            case 'G': return kNesGold;
            case 'B': return kNesBlack;
            case 'S': return kNesSilverDark;
            default:  return kTransparent;
        }
    };

    blit_16x16_chars(px, kEagleSheetWidth, 0U, kEagleAlive, map_eagle);
    blit_16x16_chars(px, kEagleSheetWidth, 1U, kEagleDead, map_eagle);
    return px;
}

std::vector<wope::u8> build_bullet_sheet_rgba() {
    std::vector<wope::u8> px(static_cast<wope::usize>(kBulletSheetWidth) * kBulletSheetHeight * 4U,
                             0U);
    for (wope::u32 d = 0U; d < 4U; ++d) {
        const wope::u32 ox = d * kBulletSize;
        for (wope::u32 y = 0U; y < 4U; ++y) {
            for (wope::u32 x = 0U; x < 4U; ++x) {
                const bool center = (x >= 1U && x <= 2U && y >= 1U && y <= 2U);
                if (center) {
                    plot_rgba(px, kBulletSheetWidth, ox + x, y, kNesWhite);
                }
            }
        }
    }
    return px;
}

std::vector<wope::u8> build_explosion_sheet_rgba() {
    std::vector<wope::u8> px(
        static_cast<wope::usize>(kExplosionSheetWidth) * kExplosionSheetHeight * 4U, 0U);
    static constexpr std::array<wope::f32, 3> kRadii = {4.0F, 8.0F, 11.5F};
    for (wope::u32 f = 0U; f < kExplosionSheetCols; ++f) {
        const wope::f32 r = kRadii[f];
        for (wope::u32 y = 0U; y < kExplosionSize; ++y) {
            for (wope::u32 x = 0U; x < kExplosionSize; ++x) {
                const wope::f32 dx = static_cast<wope::f32>(x) - 11.5F;
                const wope::f32 dy = static_cast<wope::f32>(y) - 11.5F;
                const wope::f32 dist = std::sqrt(dx * dx + dy * dy);
                const bool spike = (std::abs(dx) < 2.2F || std::abs(dy) < 2.2F ||
                                    std::abs(std::abs(dx) - std::abs(dy)) < 2.2F);
                wope::Color c = kTransparent;
                if (dist <= r * 0.45F) {
                    c = kNesWhite;
                } else if (dist <= r * 0.78F) {
                    c = kNesOrange;
                } else if (dist <= r && spike) {
                    c = kNesRed;
                }
                plot_rgba(px, kExplosionSheetWidth, f * kExplosionSize + x, y, c);
            }
        }
    }
    return px;
}

std::vector<wope::u8> build_spawn_star_sheet_rgba() {
    std::vector<wope::u8> px(
        static_cast<wope::usize>(kSpawnStarSheetWidth) * kSpawnStarSheetHeight * 4U, 0U);
    static constexpr std::array<wope::f32, 4> kArmLen = {3.0F, 5.0F, 7.0F, 4.0F};
    for (wope::u32 f = 0U; f < kSpawnStarSheetCols; ++f) {
        const wope::f32 len = kArmLen[f];
        for (wope::u32 y = 0U; y < 16U; ++y) {
            for (wope::u32 x = 0U; x < 16U; ++x) {
                const wope::f32 dx = std::abs(static_cast<wope::f32>(x) - 7.5F);
                const wope::f32 dy = std::abs(static_cast<wope::f32>(y) - 7.5F);
                const bool cross = (dx < 1.3F && dy <= len) || (dy < 1.3F && dx <= len);
                const bool diag = (std::abs(dx - dy) < 1.3F && dx <= len * 0.75F);
                if (cross || diag) {
                    plot_rgba(px, kSpawnStarSheetWidth, f * 16U + x, y,
                              (dx + dy < 2.5F) ? kNesWhite : kNesGoldLight);
                }
            }
        }
    }
    return px;
}

std::vector<wope::u8> build_shield_sheet_rgba() {
    std::vector<wope::u8> px(static_cast<wope::usize>(kShieldSheetWidth) * kShieldSheetHeight * 4U,
                             0U);
    for (wope::u32 f = 0U; f < kShieldSheetCols; ++f) {
        for (wope::u32 y = 0U; y < 16U; ++y) {
            for (wope::u32 x = 0U; x < 16U; ++x) {
                const bool border = (x == 0U || x == 15U || y == 0U || y == 15U);
                if (border && ((x + y + f) % 2U == 0U)) {
                    plot_rgba(px, kShieldSheetWidth, f * 16U + x, y,
                              (f == 0U) ? kNesWhite : kNesCyan);
                }
            }
        }
    }
    return px;
}

std::vector<wope::u8> build_powerup_sheet_rgba() {
    std::vector<wope::u8> px(static_cast<wope::usize>(kPowerUpSheetWidth) * kPowerUpSheetHeight * 4U,
                             0U);
    for (wope::u32 i = 0U; i < kPowerUpSheetCols; ++i) {
        const wope::u32 ox = i * 16U;
        for (wope::u32 y = 0U; y < 16U; ++y) {
            for (wope::u32 x = 0U; x < 16U; ++x) {
                const bool outer = (x == 0U || x == 15U || y == 0U || y == 15U);
                const bool inner = (x == 1U || x == 14U || y == 1U || y == 14U);
                wope::Color c = kNesBlack;
                if (outer) {
                    c = kNesWhite;
                } else if (inner) {
                    c = kNesSilverDark;
                }
                plot_rgba(px, kPowerUpSheetWidth, ox + x, y, c);
            }
        }

        const PowerUpKind kind = static_cast<PowerUpKind>(i);
        for (wope::u32 y = 3U; y < 13U; ++y) {
            for (wope::u32 x = 3U; x < 13U; ++x) {
                const int cx = static_cast<int>(x) - 7;
                const int cy = static_cast<int>(y) - 7;
                wope::Color icon = kTransparent;
                switch (kind) {
                    case PowerUpKind::Star:
                        if ((std::abs(cx) <= 1 && std::abs(cy) <= 4) ||
                            (std::abs(cy) <= 1 && std::abs(cx) <= 4) ||
                            (std::abs(cx) == 2 && std::abs(cy) == 2)) {
                            icon = kNesGold;
                        }
                        break;
                    case PowerUpKind::Helmet:
                        if ((cy >= -3 && cy <= 2 && cx * cx + cy * cy <= 16) ||
                            (cy == 3 && std::abs(cx) <= 4)) {
                            icon = kNesCyan;
                        }
                        break;
                    case PowerUpKind::Shovel:
                        if ((cx >= -1 && cx <= 0 && cy >= -4 && cy <= 1) ||
                            (cy >= 2 && cy <= 4 && std::abs(cx) <= 3)) {
                            icon = kNesSilver;
                        }
                        break;
                    case PowerUpKind::Clock:
                        if (cx * cx + cy * cy <= 18 && cx * cx + cy * cy >= 10) {
                            icon = kNesWhite;
                        } else if ((cx == 0 && cy <= 0 && cy >= -3) ||
                                   (cy == 0 && cx >= 0 && cx <= 3)) {
                            icon = kNesOrange;
                        }
                        break;
                    case PowerUpKind::Grenade:
                        if (cx * cx + (cy - 1) * (cy - 1) <= 12) {
                            icon = kNesRed;
                        } else if (cy >= -4 && cy <= -2 && std::abs(cx) <= 1) {
                            icon = kNesGold;
                        }
                        break;
                    case PowerUpKind::ExtraLife:
                        if ((cy >= -2 && cy <= 3 && std::abs(cx) <= 4) ||
                            (cy >= -4 && cy <= -2 && std::abs(cx) <= 1)) {
                            icon = kNesGreen;
                        }
                        break;
                    default:
                        break;
                }
                if (icon.a != 0U) {
                    plot_rgba(px, kPowerUpSheetWidth, ox + x, y, icon);
                }
            }
        }
    }
    return px;
}

std::vector<wope::u8> build_hud_icons_rgba() {
    std::vector<wope::u8> px(static_cast<wope::usize>(kHudIconWidth) * kHudIconHeight * 4U, 0U);
    // 0: Enemy icon (8x8)
    static constexpr std::array<const char*, 8> kEnemyIcon = {
        " 11  11 ", " 122221 ", " 121121 ", " 122221 ",
        " 122221 ", "  1221  ", "   11   ", "        ",
    };
    // 1: Player life icon (8x8)
    static constexpr std::array<const char*, 8> kLifeIcon = {
        "   11   ", "  1111  ", " 112211 ", " 112211 ",
        " 111111 ", " 11  11 ", " 11  11 ", "        ",
    };
    // 2: Stage flag (8x8)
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
                plot_rgba(px, kHudIconWidth, col * 8U + x, y, c);
            }
        }
    };
    draw_icon(0U, kEnemyIcon, kNesBlack, kNesSilverDark);
    draw_icon(1U, kLifeIcon, kNesGold, kNesGoldDark);
    draw_icon(2U, kFlagIcon, kNesBlack, kNesRed);
    return px;
}

void draw_pixel_text(wope::Renderer& renderer, wope::Vec2 pos, const char* text, wope::Color color,
                     wope::f32 scale) {
    if (text == nullptr || scale <= 0.0F) {
        return;
    }

    wope::f32 cursor_x = pos.x;
    const wope::f32 step_x = 6.0F * scale;

    for (const char* p = text; *p != '\0'; ++p) {
        const char ch = static_cast<char>(std::toupper(static_cast<unsigned char>(*p)));
        const auto glyph = glyph_5x7(ch);
        for (wope::u32 row = 0U; row < 7U; ++row) {
            const wope::u8 bits = glyph[row];
            for (wope::u32 col = 0U; col < 5U; ++col) {
                if ((bits & (1U << (4U - col))) != 0U) {
                    renderer.draw_rect_filled(
                        wope::RectF{
                            cursor_x + static_cast<wope::f32>(col) * scale,
                            pos.y + static_cast<wope::f32>(row) * scale,
                            scale,
                            scale,
                        },
                        color);
                }
            }
        }
        cursor_x += step_x;
    }
}

}  // namespace battle_city
