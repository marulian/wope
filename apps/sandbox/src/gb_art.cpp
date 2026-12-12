#include "gb_art.hpp"

#include <array>
#include <cassert>
#include <cmath>

namespace sandbox {

namespace {

using TileArt = std::array<const char*, 16>;
using HeartArt = std::array<const char*, 8>;

void plot_char(std::vector<wope::u8>& buffer, wope::u32 buf_w, wope::u32 x, wope::u32 y, char ch,
               const GbPalette& palette) {
    wope::Color c{0, 0, 0, 0};
    switch (ch) {
        case '.':
        case '0':
            c = palette.shades[0];
            break;
        case '1':
            c = palette.shades[1];
            break;
        case '2':
            c = palette.shades[2];
            break;
        case '3':
            c = palette.shades[3];
            break;
        case ' ':
        default:
            c = wope::Color{0, 0, 0, 0};
            break;
    }

    const wope::usize idx =
        (static_cast<wope::usize>(y) * static_cast<wope::usize>(buf_w) +
         static_cast<wope::usize>(x)) *
        4U;
    buffer[idx + 0U] = c.r;
    buffer[idx + 1U] = c.g;
    buffer[idx + 2U] = c.b;
    buffer[idx + 3U] = c.a;
}

void blit_16x16(std::vector<wope::u8>& buffer, wope::u32 buf_w, wope::u32 cell_x, wope::u32 cell_y,
                const TileArt& art, const GbPalette& palette) {
    for (wope::u32 py = 0U; py < 16U; ++py) {
        const char* row = art[py];
        for (wope::u32 px = 0U; px < 16U; ++px) {
            assert(row[px] != '\0');
            plot_char(buffer, buf_w, cell_x * 16U + px, cell_y * 16U + py, row[px], palette);
        }
    }
}

// --- 16x16 Link's Awakening-inspired Tiles ---

constexpr TileArt kTileGrass = {
    "................",
    "..1........1....",
    "...1............",
    "........1.......",
    ".............1..",
    ".....11.........",
    "......1.........",
    "................",
    ".1..............",
    "..1.......11....",
    "...........1....",
    ".....1..........",
    "................",
    ".........1......",
    "..11............",
    "................",
};

constexpr TileArt kTileFlowers = {
    "................",
    "..030...........",
    ".03230..........",
    "..030.....030...",
    "...2.....03230..",
    "..121.....030...",
    "...........2....",
    "..........121...",
    "................",
    "....030.........",
    "...03230........",
    "....030......1..",
    ".....2..........",
    "....121...1.....",
    "................",
    "................",
};

constexpr TileArt kTilePath = {
    "1111111111111111",
    "1000010000010001",
    "1010000010000101",
    "1000001000000001",
    "1100100001000011",
    "1000000000001001",
    "1001000100000001",
    "1000000000100001",
    "1000010000000101",
    "1100000010000011",
    "1001000000010001",
    "1000001000000001",
    "1000000001000101",
    "1010000000000001",
    "1000010000100001",
    "1111111111111111",
};

constexpr TileArt kTileTree = {
    "..333333333333..",
    ".31111111111123.",
    "3110011100111223",
    "3100001100011223",
    "3110011221112223",
    "3111112222112223",
    "3211122332222223",
    "3222222222222323",
    "3221122222112323",
    ".32222233222233.",
    "..332233332233..",
    "....33322333....",
    ".....322333.....",
    ".....322233.....",
    "....32222233....",
    "...3333333333...",
};

constexpr TileArt kTileBush = {
    "................",
    "....33333333....",
    "..331111111233..",
    ".31100111111223.",
    ".31000112211223.",
    "3111111222211223",
    "3110112233221223",
    "3211122222222223",
    "3222221122211223",
    "3221222222222323",
    ".32222233222333.",
    ".33222333322333.",
    "..333333333333..",
    "...2222222222...",
    "................",
    "................",
};

constexpr TileArt kTileWater = {
    "2222222222222222",
    "2211112222221122",
    "2100011222210112",
    "2211222222221222",
    "2222222222222222",
    "2222111222222222",
    "2221001122222222",
    "2222222222111222",
    "2222222221001122",
    "2112222222222222",
    "1011222222222222",
    "2222221111222222",
    "2222210001122222",
    "2222222222222112",
    "2222222222221012",
    "2222222222222222",
};

constexpr TileArt kTileRock = {
    "..333333333333..",
    ".30000001111123.",
    "3001111111112223",
    "3011111111222223",
    "3011221111223223",
    "3111111122222223",
    "3111112222222323",
    "3112222223222223",
    "3122222222223223",
    "3222222322222223",
    "3222222222232223",
    "3223222222222323",
    ".32222223222233.",
    ".33222222222333.",
    "..333333333333..",
    "................",
};

constexpr TileArt kTileRoof = {
    "3333333333333333",
    "3111111111111113",
    "3100100100100103",
    "3222222222222223",
    "3333333333333333",
    "3111111111111113",
    "3100100100100103",
    "3222222222222223",
    "3333333333333333",
    "3111111111111113",
    "3100100100100103",
    "3222222222222223",
    "3333333333333333",
    "3222222222222223",
    "3333333333333333",
    "2222222222222222",
};

constexpr TileArt kTileWall = {
    "3333333333333333",
    "3000000300000003",
    "3000000300000003",
    "3111111311111113",
    "3333333333333333",
    "3000300000030003",
    "3000300000030003",
    "3111311111131113",
    "3333333333333333",
    "3000000300000003",
    "3000000300000003",
    "3111111311111113",
    "3333333333333333",
    "3222222322222223",
    "3222222322222223",
    "3333333333333333",
};

constexpr TileArt kTileDoor = {
    "3333333333333333",
    "3000333333330003",
    "3003222222223003",
    "3113233223323113",
    "3333233223323333",
    "3003222222223003",
    "3003233223323003",
    "3113233223023113",
    "3333222222223333",
    "3003233223323003",
    "3003233223323003",
    "3113222222223113",
    "3333333333333333",
    "3223111111113223",
    "3223111111113223",
    "3333111111113333",
};

constexpr TileArt kTileSign = {
    "................",
    "..333333333333..",
    ".30000000000013.",
    ".30333330333013.",
    ".30000000000013.",
    ".30330333333013.",
    ".30000000000013.",
    ".31111111111123.",
    "..333333333333..",
    "......3223......",
    "......3223......",
    "......3223......",
    "......3223......",
    ".....322223.....",
    "....11333311....",
    "................",
};

constexpr TileArt kTileFence = {
    "................",
    "..333......333..",
    ".30113....30113.",
    ".30123....30123.",
    "3333333333333333",
    "3001110000111003",
    "3222222222222223",
    "3333333333333333",
    ".30123....30123.",
    "3333333333333333",
    "3001110000111003",
    "3222222222222223",
    "3333333333333333",
    ".32223....32223.",
    "..333......333..",
    "................",
};

// --- 16x16 Game Boy Hero Sprites (4 directions x 2 walk frames) ---
// ' ' = transparent, '0' = lightest, '1' = light, '2' = dark, '3' = darkest outline

// Row 0: Facing Down
constexpr TileArt kPlayerDown0 = {
    "     333333     ",
    "    31111113    ",
    "   3111111113   ",
    "  322111111223  ",
    "  323333333323  ",
    "  330030030033  ",
    "  300030030003  ",
    "   3000000003   ",
    "  332211112233  ",
    " 30132222223103 ",
    " 30131111113103 ",
    " 33331122113333 ",
    "    32222223    ",
    "    33233233    ",
    "    333  333    ",
    "                ",
};

constexpr TileArt kPlayerDown1 = {
    "     333333     ",
    "    31111113    ",
    "   3111111113   ",
    "  322111111223  ",
    "  323333333323  ",
    "  330030030033  ",
    "  300030030003  ",
    "   3000000003   ",
    "  332211112233  ",
    " 31032222223013 ",
    " 31031111113013 ",
    "  333112211333  ",
    "    32222223    ",
    "   3323  3233   ",
    "   333    333   ",
    "                ",
};

// Row 1: Facing Up
constexpr TileArt kPlayerUp0 = {
    "     333333     ",
    "    31111113    ",
    "   3111111113   ",
    "  311111111113  ",
    "  311111111113  ",
    "  321111111123  ",
    "  322211112223  ",
    "   3322222233   ",
    "  313222222313  ",
    " 30131111113103 ",
    " 30131122113103 ",
    " 33331122113333 ",
    "    32222223    ",
    "    33233233    ",
    "    333  333    ",
    "                ",
};

constexpr TileArt kPlayerUp1 = {
    "     333333     ",
    "    31111113    ",
    "   3111111113   ",
    "  311111111113  ",
    "  311111111113  ",
    "  321111111123  ",
    "  322211112223  ",
    "   3322222233   ",
    "  313222222313  ",
    " 31031111113013 ",
    " 31031122113013 ",
    "  333112211333  ",
    "    32222223    ",
    "   3323  3233   ",
    "   333    333   ",
    "                ",
};

// Row 2: Facing Left
constexpr TileArt kPlayerLeft0 = {
    "     333333     ",
    "    31111113    ",
    "   3111111113   ",
    "   32111111233  ",
    "  333333222223  ",
    "  300300322223  ",
    "  30030003223   ",
    "   300000033    ",
    "   322111223    ",
    "  30132223113   ",
    "  30131113213   ",
    "  3333111333    ",
    "    3222223     ",
    "    3323323     ",
    "    333 333     ",
    "                ",
};

constexpr TileArt kPlayerLeft1 = {
    "     333333     ",
    "    31111113    ",
    "   3111111113   ",
    "   32111111233  ",
    "  333333222223  ",
    "  300300322223  ",
    "  30030003223   ",
    "   300000033    ",
    "   322111223    ",
    "  31032223113   ",
    "  31031113213   ",
    "   333111333    ",
    "    3222223     ",
    "   3323 3233    ",
    "   333   333    ",
    "                ",
};

// Row 3: Facing Right
constexpr TileArt kPlayerRight0 = {
    "     333333     ",
    "    31111113    ",
    "   3111111113   ",
    "  33211111123   ",
    " 3222223333333  ",
    " 322223003003   ",
    "  32230003003   ",
    "   330000003    ",
    "    322111223   ",
    "   31132223103  ",
    "   31231113103  ",
    "    3331113333  ",
    "     3222223    ",
    "     3233233    ",
    "     333 333    ",
    "                ",
};

constexpr TileArt kPlayerRight1 = {
    "     333333     ",
    "    31111113    ",
    "   3111111113   ",
    "  33211111123   ",
    " 3222223333333  ",
    " 322223003003   ",
    "  32230003003   ",
    "   330000003    ",
    "    322111223   ",
    "   31132223013  ",
    "   31231113013  ",
    "    333111333   ",
    "     3222223    ",
    "    3323 3233   ",
    "    333   333   ",
    "                ",
};

constexpr HeartArt kHeartArt = {
    " 33  33 ",
    "31033113",
    "30111123",
    "31111123",
    " 311123 ",
    "  3123  ",
    "   33   ",
    "        ",
};

constexpr HeartArt kHeartEmptyArt = {
    " 33  33 ",
    "30033003",
    "30000003",
    "30000003",
    " 300003 ",
    "  3003  ",
    "   33   ",
    "        ",
};

constexpr HeartArt kMiniSwordArt = {
    "     33 ",
    "    3013",
    "   3013 ",
    " 33013  ",
    "  323   ",
    " 3233   ",
    "323     ",
    "33      ",
};

// --- 16x16 Sword Slash Sprites (4 rows: Down, Up, Left, Right) ---
constexpr TileArt kSwordDown = {
    "     333333     ",
    "     322223     ",
    "      3113      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      303       ",
    "       3        ",
    "                ",
};

constexpr TileArt kSwordUp = {
    "        3       ",
    "       303      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3013      ",
    "      3113      ",
    "     322223     ",
    "     333333     ",
    "                ",
};

constexpr TileArt kSwordLeft = {
    "                ",
    "                ",
    "                ",
    "                ",
    "             33 ",
    "  33333333333323",
    " 300000000000123",
    "3011111111111123",
    " 322222222222223",
    "             323",
    "             33 ",
    "                ",
    "                ",
    "                ",
    "                ",
    "                ",
};

constexpr TileArt kSwordRight = {
    "                ",
    "                ",
    "                ",
    "                ",
    " 33             ",
    "32333333333333  ",
    "321000000000003 ",
    "3211111111111103",
    "322222222222223 ",
    "323             ",
    " 33             ",
    "                ",
    "                ",
    "                ",
    "                ",
    "                ",
};

// --- 16x16 Game Boy Slime Enemy (2 frames) ---
constexpr TileArt kSlime0 = {
    "                ",
    "                ",
    "     333333     ",
    "   3311111233   ",
    "  310011111223  ",
    " 31001111111223 ",
    " 31113311331223 ",
    "3111130330311223",
    "3111133113311223",
    "3211111111112223",
    "3221111111122223",
    " 32222222222223 ",
    "  333333333333  ",
    "                ",
    "                ",
    "                ",
};

constexpr TileArt kSlime1 = {
    "                ",
    "                ",
    "                ",
    "                ",
    "    33333333    ",
    "  331001111233  ",
    " 31001111111223 ",
    " 31113311331223 ",
    "3111130330311223",
    "3111133113311223",
    "3221111111112223",
    "3222222222222223",
    " 33333333333333 ",
    "                ",
    "                ",
    "                ",
};

// --- 16x16 Floor Spikes Hazard ---
constexpr TileArt kSpikesArt = {
    "                ",
    "  33        33  ",
    "  303      303  ",
    " 30123    30123 ",
    " 30123    30123 ",
    "3011223  3011223",
    "3333333  3333333",
    "      3333      ",
    "  33  3013  33  ",
    "  303 3013 303  ",
    " 30123312330123 ",
    " 30123333330123 ",
    "3011223  3011223",
    "3333333  3333333",
    "                ",
    "                ",
};

// --- 32x32 (2x2 = 4 tiles) Giant Slime Mini-Boss ---
using BigTileArt = std::array<const char*, kBigEnemySize>;

[[nodiscard]] constexpr bool is_valid_big_art(const BigTileArt& art) noexcept {
    for (const char* row : art) {
        wope::usize len = 0U;
        while (row[len] != '\0') {
            ++len;
        }
        if (len != kBigEnemySize) {
            return false;
        }
    }
    return true;
}

constexpr BigTileArt kBigSlime0 = {
    "                                ",
    "          33    33    33        ",
    "          303  3003  303        ",
    "          30133011033103        ",
    "          31111111111113        ",
    "          32222222222223        ",
    "        333333333333333333      ",
    "      3311111111111111111133    ",
    "     311000011111111111111223   ",
    "    31100011111111111111111223  ",
    "   3110011111111111111111112223 ",
    "  311001111111111111111111112223",
    "  311011133311111111133311112223",
    " 3111111330331111111330331111223",
    " 3111111333331111111333331111223",
    " 3111111133311111111133311111223",
    " 3111111111111111111111111111223",
    " 3111111111113333331111111111223",
    " 3111111111132222223111111112223",
    " 3211111111111111111111111122223",
    " 3221111111111111111111111222223",
    " 3222111111111111111111112222223",
    " 3222211111111111111111122222223",
    " 3222222222222222222222222222223",
    "  32222222222222222222222222223 ",
    "  33222222222222222222222222233 ",
    "   333333333333333333333333333  ",
    "                                ",
    "                                ",
    "                                ",
    "                                ",
    "                                ",
};

constexpr BigTileArt kBigSlime1 = {
    "                                ",
    "                                ",
    "                                ",
    "          33    33    33        ",
    "          303  3003  303        ",
    "          30133011033103        ",
    "          31111111111113        ",
    "          32222222222223        ",
    "       33333333333333333333     ",
    "     331111111111111111111133   ",
    "   3311000011111111111111112233 ",
    "  311000111111111111111111112223",
    " 3110011111111111111111111111223",
    " 3110111333111111111333111111223",
    "31111113303311111113303311111223",
    "31111113333311111113333311111223",
    "31111111333111111111333111111223",
    "31111111111111111111111111111223",
    "31111111111133333311111111112223",
    "32111111111322222231111111122223",
    "32211111111111111111111111222223",
    "32221111111111111111111112222223",
    "32222111111111111111111122222223",
    "32222222222222222222222222222223",
    " 322222222222222222222222222223 ",
    " 332222222222222222222222222233 ",
    "  3333333333333333333333333333  ",
    "                                ",
    "                                ",
    "                                ",
    "                                ",
    "                                ",
};

static_assert(is_valid_big_art(kBigSlime0), "kBigSlime0 rows must be 32 chars");
static_assert(is_valid_big_art(kBigSlime1), "kBigSlime1 rows must be 32 chars");

void blit_32x32(std::vector<wope::u8>& buffer, wope::u32 buf_w, wope::u32 cell_x,
                wope::u32 cell_y, const BigTileArt& art, const GbPalette& palette) {
    for (wope::u32 py = 0U; py < kBigEnemySize; ++py) {
        const char* row = art[py];
        for (wope::u32 px = 0U; px < kBigEnemySize; ++px) {
            plot_char(buffer, buf_w, cell_x * kBigEnemySize + px, cell_y * kBigEnemySize + py,
                      row[px], palette);
        }
    }
}

}  // namespace

const std::array<GbPalette, 3>& get_palettes() noexcept {
    static constexpr std::array<GbPalette, 3> kPalettes = {{
        // 0: Classic DMG-01 Olive Green
        GbPalette{
            .shades = {{
                {224, 248, 208, 255},
                {136, 192, 112, 255},
                {52, 104, 86, 255},
                {8, 24, 32, 255},
            }},
            .name = "DMG Olive",
        },
        // 1: Game Boy Pocket Grayscale
        GbPalette{
            .shades = {{
                {232, 239, 224, 255},
                {164, 176, 154, 255},
                {88, 99, 80, 255},
                {24, 32, 24, 255},
            }},
            .name = "Pocket",
        },
        // 2: Koholint Warm (GBC-inspired muted tones)
        GbPalette{
            .shades = {{
                {248, 240, 200, 255},
                {152, 200, 104, 255},
                {64, 112, 88, 255},
                {16, 32, 40, 255},
            }},
            .name = "Koholint",
        },
    }};
    return kPalettes;
}

std::vector<wope::u8> build_tileset_rgba(const GbPalette& palette) {
    static constexpr std::array<const TileArt*, 12> kTiles = {
        &kTileGrass,  &kTileFlowers, &kTilePath, &kTileTree,
        &kTileBush,   &kTileWater,   &kTileRock, &kTileRoof,
        &kTileWall,   &kTileDoor,    &kTileSign, &kTileFence,
    };

    std::vector<wope::u8> pixels(static_cast<wope::usize>(kTilesetWidth) *
                                     static_cast<wope::usize>(kTilesetHeight) * 4U,
                                 0U);

    for (wope::u32 i = 0U; i < static_cast<wope::u32>(kTiles.size()); ++i) {
        const wope::u32 cx = i % kTilesetCols;
        const wope::u32 cy = i / kTilesetCols;
        blit_16x16(pixels, kTilesetWidth, cx, cy, *kTiles[i], palette);
    }

    return pixels;
}

std::vector<wope::u8> build_player_sheet_rgba(const GbPalette& palette) {
    static constexpr std::array<std::array<const TileArt*, 2>, 4> kFrames = {{
        {{&kPlayerDown0, &kPlayerDown1}},
        {{&kPlayerUp0, &kPlayerUp1}},
        {{&kPlayerLeft0, &kPlayerLeft1}},
        {{&kPlayerRight0, &kPlayerRight1}},
    }};

    std::vector<wope::u8> pixels(static_cast<wope::usize>(kPlayerSheetWidth) *
                                     static_cast<wope::usize>(kPlayerSheetHeight) * 4U,
                                 0U);

    for (wope::u32 row = 0U; row < kPlayerSheetRows; ++row) {
        for (wope::u32 col = 0U; col < kPlayerSheetCols; ++col) {
            blit_16x16(pixels, kPlayerSheetWidth, col, row, *kFrames[row][col], palette);
        }
    }

    return pixels;
}

namespace {

std::vector<wope::u8> build_8x8_rgba(const HeartArt& art, const GbPalette& palette) {
    std::vector<wope::u8> pixels(static_cast<wope::usize>(kHeartSize) *
                                     static_cast<wope::usize>(kHeartSize) * 4U,
                                 0U);

    for (wope::u32 py = 0U; py < kHeartSize; ++py) {
        const char* row = art[py];
        for (wope::u32 px = 0U; px < kHeartSize; ++px) {
            assert(row[px] != '\0');
            plot_char(pixels, kHeartSize, px, py, row[px], palette);
        }
    }

    return pixels;
}

}  // namespace

std::vector<wope::u8> build_sword_sheet_rgba(const GbPalette& palette) {
    static constexpr std::array<const TileArt*, 4> kSwordDirs = {
        &kSwordDown,
        &kSwordUp,
        &kSwordLeft,
        &kSwordRight,
    };

    std::vector<wope::u8> pixels(static_cast<wope::usize>(kSwordSheetWidth) *
                                     static_cast<wope::usize>(kSwordSheetHeight) * 4U,
                                 0U);

    for (wope::u32 row = 0U; row < 4U; ++row) {
        blit_16x16(pixels, kSwordSheetWidth, 0U, row, *kSwordDirs[row], palette);
    }

    return pixels;
}

std::vector<wope::u8> build_enemy_sheet_rgba(const GbPalette& palette) {
    static constexpr std::array<const TileArt*, 2> kEnemyFrames = {&kSlime0, &kSlime1};

    std::vector<wope::u8> pixels(static_cast<wope::usize>(kEnemySheetWidth) *
                                     static_cast<wope::usize>(kEnemySheetHeight) * 4U,
                                 0U);

    for (wope::u32 col = 0U; col < kEnemySheetCols; ++col) {
        blit_16x16(pixels, kEnemySheetWidth, col, 0U, *kEnemyFrames[col], palette);
    }

    return pixels;
}

std::vector<wope::u8> build_big_enemy_sheet_rgba(const GbPalette& palette) {
    static constexpr std::array<const BigTileArt*, 2> kBigEnemyFrames = {&kBigSlime0, &kBigSlime1};

    std::vector<wope::u8> pixels(static_cast<wope::usize>(kBigEnemySheetWidth) *
                                     static_cast<wope::usize>(kBigEnemySheetHeight) * 4U,
                                 0U);

    for (wope::u32 col = 0U; col < kBigEnemySheetCols; ++col) {
        blit_32x32(pixels, kBigEnemySheetWidth, col, 0U, *kBigEnemyFrames[col], palette);
    }

    return pixels;
}

std::vector<wope::u8> build_spikes_rgba(const GbPalette& palette) {
    std::vector<wope::u8> pixels(static_cast<wope::usize>(kTileSize) *
                                     static_cast<wope::usize>(kTileSize) * 4U,
                                 0U);
    blit_16x16(pixels, kTileSize, 0U, 0U, kSpikesArt, palette);
    return pixels;
}

std::vector<wope::u8> build_heart_icon_rgba(const GbPalette& palette) {
    return build_8x8_rgba(kHeartArt, palette);
}

std::vector<wope::u8> build_heart_empty_rgba(const GbPalette& palette) {
    return build_8x8_rgba(kHeartEmptyArt, palette);
}

std::vector<wope::u8> build_mini_sword_rgba(const GbPalette& palette) {
    return build_8x8_rgba(kMiniSwordArt, palette);
}

namespace {

struct CloudBlob {
    wope::f32 cx;
    wope::f32 cy;
    wope::f32 rx;
    wope::f32 ry;
};

constexpr std::array<std::array<int, 4>, 4> kBayer4x4 = {{
    {{0, 8, 2, 10}},
    {{12, 4, 14, 6}},
    {{3, 11, 1, 9}},
    {{15, 7, 13, 5}},
}};

// Procedurally draws a cutout Game Boy cloud (union of ellipses, flat bottom) into one 64x32
// cell of the sheet using 4 shades: '3' outline, '0' top highlight, '2' underside, '1' body,
// applying a 4x4 ordered Bayer dissolve mask for dither_row in [0, kCloudDitherLevels - 1].
template <wope::usize N>
void blit_cloud(std::vector<wope::u8>& buffer, wope::u32 buf_w, wope::u32 cell_x,
                wope::u32 dither_row, const std::array<CloudBlob, N>& blobs,
                const GbPalette& palette) {
    constexpr int kW = static_cast<int>(kCloudWidth);
    constexpr int kH = static_cast<int>(kCloudHeight);
    constexpr int kFlatBottomRow = 26;
    const int threshold = static_cast<int>((dither_row + 1U) * (16U / kCloudDitherLevels));

    std::array<std::array<bool, kCloudWidth>, kCloudHeight> filled{};
    for (int y = 0; y <= kFlatBottomRow; ++y) {
        for (int x = 0; x < kW; ++x) {
            const wope::f32 px = static_cast<wope::f32>(x) + 0.5F;
            const wope::f32 py = static_cast<wope::f32>(y) + 0.5F;
            for (const auto& b : blobs) {
                const wope::f32 dx = (px - b.cx) / b.rx;
                const wope::f32 dy = (py - b.cy) / b.ry;
                if (dx * dx + dy * dy <= 1.0F) {
                    filled[static_cast<wope::usize>(y)][static_cast<wope::usize>(x)] = true;
                    break;
                }
            }
        }
    }

    const auto is_filled = [&filled](int x, int y) {
        if (x < 0 || y < 0 || x >= kW || y >= kH) {
            return false;
        }
        return filled[static_cast<wope::usize>(y)][static_cast<wope::usize>(x)];
    };
    const auto is_edge = [&is_filled](int x, int y) {
        return is_filled(x, y) &&
               (!is_filled(x - 1, y) || !is_filled(x + 1, y) || !is_filled(x, y - 1) ||
                !is_filled(x, y + 1));
    };

    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            char ch = ' ';
            const int bayer =
                kBayer4x4[static_cast<wope::usize>(y & 3)][static_cast<wope::usize>(x & 3)];
            if (is_filled(x, y) && bayer < threshold) {
                if (is_edge(x, y)) {
                    ch = '3';
                } else if (is_edge(x, y - 1) || is_edge(x, y - 2)) {
                    ch = '0';
                } else if (is_edge(x, y + 1) || is_edge(x, y + 2)) {
                    ch = '2';
                } else {
                    ch = '1';
                }
            }
            plot_char(buffer, buf_w, cell_x * kCloudWidth + static_cast<wope::u32>(x),
                      dither_row * kCloudHeight + static_cast<wope::u32>(y), ch, palette);
        }
    }
}

}  // namespace

std::vector<wope::u8> build_cloud_sheet_rgba(const GbPalette& palette) {
    static constexpr std::array<CloudBlob, 5> kLargeCloud = {{
        {14.0F, 19.0F, 12.0F, 8.0F},
        {27.0F, 13.0F, 14.0F, 10.0F},
        {40.0F, 14.0F, 12.0F, 9.0F},
        {50.0F, 20.0F, 11.0F, 7.0F},
        {32.0F, 21.0F, 24.0F, 6.0F},
    }};
    static constexpr std::array<CloudBlob, 4> kSmallCloud = {{
        {18.0F, 19.0F, 10.0F, 7.0F},
        {32.0F, 14.0F, 13.0F, 10.0F},
        {45.0F, 19.0F, 10.0F, 7.0F},
        {32.0F, 21.0F, 18.0F, 5.0F},
    }};

    std::vector<wope::u8> pixels(static_cast<wope::usize>(kCloudSheetWidth) *
                                     static_cast<wope::usize>(kCloudSheetHeight) * 4U,
                                 0U);
    for (wope::u32 row = 0U; row < kCloudDitherLevels; ++row) {
        blit_cloud(pixels, kCloudSheetWidth, 0U, row, kLargeCloud, palette);
        blit_cloud(pixels, kCloudSheetWidth, 1U, row, kSmallCloud, palette);
    }
    return pixels;
}

}  // namespace sandbox
