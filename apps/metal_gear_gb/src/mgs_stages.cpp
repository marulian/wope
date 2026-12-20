#include "mgs_stages.hpp"

#include <array>
#include <cassert>

namespace metal_gear {

namespace {

using LayoutRows = std::array<const char*, kMapRows>;

[[nodiscard]] TileId char_to_base_tile(char ch) noexcept {
    switch (ch) {
        case '.':
            return TileId::Floor;
        case ',':
            return TileId::FloorAlt;
        case '#':
            return TileId::Wall;
        case 'W':
            return TileId::WallTop;
        case 'C':
            return TileId::LowCrate;
        case 'V':
            return TileId::CrawlVent;
        case 'G':
            return TileId::MetalGrate;
        case '~':
            return TileId::WaterPuddle;
        case 'D':
            return TileId::LockedDoor;
        case 'O':
            return TileId::OpenDoor;
        case 'E':
            return TileId::Elevator;
        case 'H':
            return TileId::HazardStripe;
        case 'M':
            return TileId::MetalGearDeck;
        case 'X':
            return TileId::MetalGearHull;
        default:
            return TileId::Floor;
    }
}

void populate_stage_tiles(const LayoutRows& layout, StageData& out) {
    out.base_tiles.assign(static_cast<wope::usize>(kMapCols * kMapRows), 0U);
    out.fg_tiles.assign(static_cast<wope::usize>(kMapCols * kMapRows), 0U);

    for (wope::u32 y = 0U; y < kMapRows; ++y) {
        const char* row = layout[y];
        for (wope::u32 x = 0U; x < kMapCols; ++x) {
            const wope::usize idx = static_cast<wope::usize>(y * kMapCols + x);
            const char ch = row[x];
            if (ch == 'v') {
                // Overhead crawl vent roof: CrawlVent on base, VentRoof on foreground layer.
                out.base_tiles[idx] = static_cast<wope::u16>(TileId::CrawlVent);
                out.fg_tiles[idx] = static_cast<wope::u16>(TileId::VentRoof);
            } else {
                out.base_tiles[idx] = static_cast<wope::u16>(char_to_base_tile(ch));
                out.fg_tiles[idx] = 0U;
            }
        }
    }
}

// Verify in debug builds that every spawn/waypoint sits on a tile walkable standing.
void validate_stage(const StageData& s) {
    const auto flags = build_base_tile_flags();
    const auto is_clear = [&](wope::i32 tx, wope::i32 ty) {
        if (tx < 0 || ty < 0 || tx >= static_cast<wope::i32>(kMapCols) ||
            ty >= static_cast<wope::i32>(kMapRows)) {
            return false;
        }
        const wope::u16 tid =
            s.base_tiles[static_cast<wope::usize>(ty) * kMapCols + static_cast<wope::usize>(tx)];
        return (flags[tid] & (wope::tile_flag::kSolid | wope::tile_flag::kBlocksStanding)) == 0U;
    };
    assert(is_clear(s.player_tile_x, s.player_tile_y));
    assert(is_clear(s.exit_tile_x, s.exit_tile_y));
    for (const auto& g : s.guards) {
        assert(is_clear(g.tile_x, g.tile_y));
        for (const auto& pt : g.patrol_tiles) {
            assert(is_clear(pt.first, pt.second));
        }
    }
    for (const auto& p : s.pickups) {
        assert(is_clear(p.tile_x, p.tile_y));
    }
    (void)is_clear;
}

}  // namespace

wope::u32 get_stage_count() noexcept {
    return 3U;
}

StageData build_stage(wope::u32 index) {
    StageData stage{};

    if (index == 0U) {
        // Stage 1: DOCK ENTRY
        // Demonstrates wall-flatten + shimmy + corner peek, knock lure, crawl vent shortcut,
        // noisy grates/puddles (silent crawl vs audible walk), cardboard box, and elevator exit.
        constexpr LayoutRows kLayout = {
            "WWWWWWWWWWWWWWWWWWWWWWWW",  // 0
            "W.#....#..GGG...#..HHHEW",  // 1
            "W.#.CC.#..,,,...#..HH..W",  // 2
            "W...,,......,......##..W",  // 3
            "W.####.VVvvvvv..#......W",  // 4
            "W.,.,..#...C....#..CC..W",  // 5
            "W.,.~..#...,....#......W",  // 6
            "W...,..####.####...,,..W",  // 7
            "W.CC...,,,,.,,,,...GG..W",  // 8
            "W......,,,,..,,,...,,..W",  // 9
            "W.##...####..###...##..W",  // 10
            "W..#...,,,,..,.....#...W",  // 11
            "W..#...,...CC.,...~#...W",  // 12
            "W..,,,,...,,,,...,,,...W",  // 13
            "W..,,,,...,,,,...,,,...W",  // 14
            "WWWWWWWWWWWWWWWWWWWWWWWW",  // 15
        };
        stage.name = "DOCK ENTRY";
        stage.codec_line1 = "WALL:PUSH  KNOCK:SPACE";
        stage.codec_line2 = "CRAWL:C    REACH ELEV";
        populate_stage_tiles(kLayout, stage);
        stage.player_tile_x = 1;
        stage.player_tile_y = 13;
        stage.player_facing = FacingDirection::Right;
        stage.exit_tile_x = 22;
        stage.exit_tile_y = 1;
        stage.guards = {
            {9, 8, FacingDirection::Right, {{8, 8}, {15, 8}, {15, 9}, {8, 9}}},
            {14, 3, FacingDirection::Left, {{11, 3}, {15, 3}, {15, 5}, {12, 5}}},
            {20, 6, FacingDirection::Down, {{20, 6}, {20, 9}, {22, 9}, {22, 6}}},
        };
        stage.pickups = {
            {4, 1, PickupKind::CardboardBox, 1},
            {19, 13, PickupKind::Ration, 1},
        };
    } else if (index == 1U) {
        // Stage 2: COMM CORRIDOR
        // Introduces security cameras, low-crate cover (crawling conceals), Keycard LV.1,
        // silenced SOCOM pickup, and locked blast door before the elevator.
        constexpr LayoutRows kLayout = {
            "WWWWWWWWWWWWWWWWWWWWWWWW",  // 0
            "W..,,,.#....,,,.#..HHHEW",  // 1
            "W..C,C.#..#####.#..HH..W",  // 2
            "W......#..#,,,#.#..##DDW",  // 3
            "W..GG..#..#,,,#....,,..W",  // 4
            "W..,,,,...,,..,,,,.,,..W",  // 5
            "W.####.VVvvv..####.##..W",  // 6
            "W.,..,.#..C...#..,.#...W",  // 7
            "W.,CC,.#..,...#.,,.#...W",  // 8
            "W.,..,.###.###..,,.#...W",  // 9
            "W..~~..,,,.,,,..GG.#...W",  // 10
            "W......C.C.,...,,,,#...W",  // 11
            "W.##...###.###..##.....W",  // 12
            "W..,,..,,,.,,,..,,,....W",  // 13
            "W..,,..,,,.,,,..,,,....W",  // 14
            "WWWWWWWWWWWWWWWWWWWWWWWW",  // 15
        };
        stage.name = "COMM CORRIDOR";
        stage.codec_line1 = "FIND KEYCARD LV.1";
        stage.codec_line2 = "USE CRATES & CRAWL";
        populate_stage_tiles(kLayout, stage);
        stage.player_tile_x = 1;
        stage.player_tile_y = 13;
        stage.player_facing = FacingDirection::Right;
        stage.exit_tile_x = 22;
        stage.exit_tile_y = 1;
        stage.start_with_box = true;
        stage.guards = {
            {7, 5, FacingDirection::Right, {{7, 5}, {14, 5}}},
            {11, 10, FacingDirection::Down, {{8, 10}, {14, 10}}},
            {21, 5, FacingDirection::Down, {{21, 5}, {21, 12}, {22, 12}, {22, 5}}},
        };
        stage.cameras = {
            {5, 1, kPi * 0.5F, 0.70F, 1.15F, 68.0F},
            {17, 4, kPi * 0.5F, 0.65F, 1.0F, 66.0F},
        };
        stage.pickups = {
            {12, 3, PickupKind::Keycard, 1},
            {2, 8, PickupKind::Socom, 8},
            {15, 8, PickupKind::Ration, 1},
        };
    } else {
        // Stage 3: GANDER HANGAR
        // Final infiltration around the Metal Gear GANDER hull bay with dual ducts,
        // 5 patrolling guards, 2 sweeping cameras, Keycard LV.1, and locked exit blast door.
        constexpr LayoutRows kLayout = {
            "WWWWWWWWWWWWWWWWWWWWWWWW",  // 0
            "W..,,,..M.GG.M..#..HHHEW",  // 1
            "W..C,C..M.XX.M..#..HH..W",  // 2
            "W.......M.XX.M..#..##DDW",  // 3
            "W.####..M.XX.M..#..,,,.W",  // 4
            "W.,GG,..M.XX.M..VVvv...W",  // 5
            "W.,..,...,,,,...#..CC..W",  // 6
            "W.####..##..##..#..,,,.W",  // 7
            "W.,..,.VVvvv..,.##.###.W",  // 8
            "W.,CC,....C...,.GG.,,,.W",  // 9
            "W.,..,.###..###..,,~~~.W",  // 10
            "W..~~..,,,..,,,...,,,,.W",  // 11
            "W..CC..###..###...####.W",  // 12
            "W..,,,.,,,..,,,...,,,..W",  // 13
            "W..,,,.,,,..,,,...,,,..W",  // 14
            "WWWWWWWWWWWWWWWWWWWWWWWW",  // 15
        };
        stage.name = "GANDER HANGAR";
        stage.codec_line1 = "SNEAK PAST GANDER BAY";
        stage.codec_line2 = "CARD -> CARGO ELEV";
        populate_stage_tiles(kLayout, stage);
        stage.player_tile_x = 1;
        stage.player_tile_y = 13;
        stage.player_facing = FacingDirection::Right;
        stage.exit_tile_x = 22;
        stage.exit_tile_y = 1;
        stage.start_with_box = true;
        stage.start_with_socom = true;
        stage.start_ammo = 6;
        stage.start_rations = 1;
        stage.guards = {
            {7, 6, FacingDirection::Right, {{7, 6}, {14, 6}}},
            {15, 1, FacingDirection::Down, {{15, 1}, {15, 4}}},
            {11, 10, FacingDirection::Left, {{10, 10}, {10, 14}, {11, 14}, {11, 10}}},
            {20, 9, FacingDirection::Down, {{18, 9}, {22, 9}}},
            {4, 10, FacingDirection::Down, {{1, 10}, {5, 10}}},
        };
        stage.cameras = {
            {6, 1, kPi * 0.5F, 0.72F, 1.25F, 70.0F},
            {19, 4, kPi * 0.5F, 0.65F, 1.10F, 64.0F},
        };
        stage.pickups = {
            {1, 1, PickupKind::Keycard, 1},
            {13, 13, PickupKind::Ammo, 6},
            {22, 13, PickupKind::Ration, 1},
        };
    }

    validate_stage(stage);
    return stage;
}

}  // namespace metal_gear
