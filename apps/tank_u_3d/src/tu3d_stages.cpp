#include "tu3d_stages.hpp"

#include <array>
#include <vector>

namespace tank_u_3d {

namespace {

using StageAscii = std::array<const char*, kGridSize>;

[[nodiscard]] constexpr bool is_valid_stage(const StageAscii& layout) noexcept {
    for (const char* row : layout) {
        wope::usize len = 0U;
        while (row[len] != '\0') {
            ++len;
        }
        if (len != kGridSize) {
            return false;
        }
    }
    return true;
}

// Stage 1: Classic Arena (brick corridors, central steel divider, forest flanks).
constexpr StageAscii kStage1Layout = {
    "..BB..BB....BB....BB..BB..",  // 0
    "..BB..BB..........BB..BB..",  // 1
    "..BB..BB..BB..BB..BB..BB..",  // 2
    "..BB..BB..BB..BB..BB..BB..",  // 3
    "..BB..BB..BBSSBB..BB..BB..",  // 4
    "..........BBSSBB..........",  // 5
    "FF..BBBB..........BBBB..FF",  // 6
    "FF..BBBB..BB..BB..BBBB..FF",  // 7
    "....BBBB..BB..BB..BBBB....",  // 8
    "..........BB..BB..........",  // 9
    "BB..SSBBBB......BBBBSS..BB",  // 10
    "BB..SSBBBB......BBBBSS..BB",  // 11
    "..........BB..BB..........",  // 12
    "..BBBB....BB..BB....BBBB..",  // 13
    "..BBBB..FF......FF..BBBB..",  // 14
    "..BB....FF..BB..FF....BB..",  // 15
    "..BB........BB........BB..",  // 16
    "......BBBB..BB..BBBB......",  // 17
    "..BB..BBBB......BBBB..BB..",  // 18
    "..BB..BB..........BB..BB..",  // 19
    "..BB..BB..BBBBBB..BB..BB..",  // 20
    "..........BBBBBB..........",  // 21
    "..BB..................BB..",  // 22
    "..BB.......BBBB.......BB..",  // 23
    "...........BEEB...........",  // 24
    "...........BEEB...........",  // 25
};

// Stage 2: River Crossing (water canal, bridges, ice patches, steel pillboxes).
constexpr StageAscii kStage2Layout = {
    "..BB....SS......SS....BB..",  // 0
    "..BB....SS......SS....BB..",  // 1
    "..BB..BBBB..BB..BBBB..BB..",  // 2
    "......BBBB..BB..BBBB......",  // 3
    "WW..WW......II......WW..WW",  // 4
    "WW..WW..SS..II..SS..WW..WW",  // 5
    "WWWWWW..SSIIIIIIIS..WWWWWW",  // 6
    "WWWWWW......II......WWWWWW",  // 7
    "..FF....BBBB..BBBB....FF..",  // 8
    "..FF....BBBB..BBBB....FF..",  // 9
    "....SS..............SS....",  // 10
    "....SS..BBBB..BBBB..SS....",  // 11
    "BB......BBBB..BBBB......BB",  // 12
    "BB..FF..............FF..BB",  // 13
    "....FF..SS......SS..FF....",  // 14
    "..BBBB..SS..BB..SS..BBBB..",  // 15
    "..BBBB......BB......BBBB..",  // 16
    "........BBBB..BBBB........",  // 17
    "..SS....BBBB..BBBB....SS..",  // 18
    "..SS..................SS..",  // 19
    "..BBBB....BBBBBB....BBBB..",  // 20
    "..BBBB....BBBBBB....BBBB..",  // 21
    "..........................",  // 22
    "...........BBBB...........",  // 23
    "...........BEEB...........",  // 24
    "...........BEEB...........",  // 25
};

// Stage 3: Iron Fortress (heavy steel bastions, ice courtyard, flanking forest).
constexpr StageAscii kStage3Layout = {
    "..SS..BB....BB....BB..SS..",  // 0
    "..SS..BB..........BB..SS..",  // 1
    "......SS..BBBBBB..SS......",  // 2
    "..BB......BBBBBB......BB..",  // 3
    "..BB..FF..SS..SS..FF..BB..",  // 4
    "......FF..SS..SS..FF......",  // 5
    "SS..BBBB....II....BBBB..SS",  // 6
    "SS..BBBB..IIIIII..BBBB..SS",  // 7
    "..........II..II..........",  // 8
    "..WW..SS..........SS..WW..",  // 9
    "..WW..SS..BBBBBB..SS..WW..",  // 10
    "..........BBBBBB..........",  // 11
    "FF..BBBB..........BBBB..FF",  // 12
    "FF..BBBB..SS..SS..BBBB..FF",  // 13
    "..........SS..SS..........",  // 14
    "..BB..SS..........SS..BB..",  // 15
    "..BB..SS..BBBBBB..SS..BB..",  // 16
    "..........BBBBBB..........",  // 17
    "..SS..BBBB......BBBB..SS..",  // 18
    "..SS..BBBB......BBBB..SS..",  // 19
    "............II............",  // 20
    "..BBBB....IIIIII....BBBB..",  // 21
    "..BBBB................BBBB",  // 22
    "...........BBBB...........",  // 23
    "...........BEEB...........",  // 24
    "...........BEEB...........",  // 25
};

// Stage 4: Colossus Pursuit (open chase lanes, steel kiting pillars, destructible brick cover).
constexpr StageAscii kStage4Layout = {
    "....BB..............BB....",  // 0
    "....BB..............BB....",  // 1
    "..........................",  // 2
    "..........................",  // 3
    "..........................",  // 4
    ".....SS............SS.....",  // 5
    ".....SS............SS.....",  // 6
    "........BBBB..BBBB........",  // 7
    "........BBBB..BBBB........",  // 8
    "..........................",  // 9
    "FF..BB..............BB..FF",  // 10
    "FF..BB....BB..BB....BB..FF",  // 11
    "FF........BBIIBB........FF",  // 12
    "..........BBIIBB..........",  // 13
    "..........................",  // 14
    ".....SS............SS.....",  // 15
    ".....SS............SS.....",  // 16
    "........BBBB..BBBB........",  // 17
    "........BBBB..BBBB........",  // 18
    "..........................",  // 19
    "..BB..................BB..",  // 20
    "..BB..................BB..",  // 21
    "..........................",  // 22
    "...........BBBB...........",  // 23
    "...........BEEB...........",  // 24
    "...........BEEB...........",  // 25
};

static_assert(is_valid_stage(kStage1Layout), "kStage1Layout must be 26x26");
static_assert(is_valid_stage(kStage2Layout), "kStage2Layout must be 26x26");
static_assert(is_valid_stage(kStage3Layout), "kStage3Layout must be 26x26");
static_assert(is_valid_stage(kStage4Layout), "kStage4Layout must be 26x26");

[[nodiscard]] constexpr wope::Vec2 cell_center(wope::u32 tx, wope::u32 ty) noexcept {
    return wope::Vec2{
        static_cast<wope::f32>(tx * kSubTileSize) + 4.0F,
        static_cast<wope::f32>(ty * kSubTileSize) + 4.0F,
    };
}

[[nodiscard]] std::vector<PropPlacement> build_stage_props(wope::u32 stage_index) {
    if (stage_index == 0U) {
        // Stage 1: Classic Arena — tactical barrels near bricks, crates, sandbags, flank towers.
        return {
            {PropKind::ExplosiveBarrel, cell_center(5U, 5U)},
            {PropKind::ExplosiveBarrel, cell_center(20U, 5U)},
            {PropKind::ExplosiveBarrel, cell_center(8U, 9U)},
            {PropKind::ExplosiveBarrel, cell_center(17U, 9U)},
            {PropKind::ExplosiveBarrel, cell_center(6U, 16U)},
            {PropKind::ExplosiveBarrel, cell_center(19U, 16U)},
            {PropKind::SupplyCrate, cell_center(1U, 5U)},
            {PropKind::SupplyCrate, cell_center(24U, 5U)},
            {PropKind::SupplyCrate, cell_center(7U, 12U)},
            {PropKind::SupplyCrate, cell_center(18U, 12U)},
            {PropKind::SupplyCrate, cell_center(12U, 19U)},
            {PropKind::SandbagBarricade, cell_center(4U, 9U)},
            {PropKind::SandbagBarricade, cell_center(21U, 9U)},
            {PropKind::SandbagBarricade, cell_center(9U, 19U)},
            {PropKind::SandbagBarricade, cell_center(16U, 19U)},
            {PropKind::WatchTower, cell_center(1U, 12U)},
            {PropKind::WatchTower, cell_center(24U, 12U)},
        };
    }
    if (stage_index == 1U) {
        // Stage 2: River Crossing — bridgehead barrels, riverside sandbags, crates, lookout towers.
        return {
            {PropKind::ExplosiveBarrel, cell_center(8U, 4U)},
            {PropKind::ExplosiveBarrel, cell_center(17U, 4U)},
            {PropKind::ExplosiveBarrel, cell_center(7U, 10U)},
            {PropKind::ExplosiveBarrel, cell_center(18U, 10U)},
            {PropKind::ExplosiveBarrel, cell_center(7U, 16U)},
            {PropKind::ExplosiveBarrel, cell_center(18U, 16U)},
            {PropKind::SupplyCrate, cell_center(11U, 10U)},
            {PropKind::SupplyCrate, cell_center(14U, 10U)},
            {PropKind::SupplyCrate, cell_center(7U, 13U)},
            {PropKind::SupplyCrate, cell_center(18U, 13U)},
            {PropKind::SandbagBarricade, cell_center(11U, 13U)},
            {PropKind::SandbagBarricade, cell_center(14U, 13U)},
            {PropKind::SandbagBarricade, cell_center(7U, 19U)},
            {PropKind::SandbagBarricade, cell_center(18U, 19U)},
            {PropKind::WatchTower, cell_center(1U, 10U)},
            {PropKind::WatchTower, cell_center(24U, 10U)},
        };
    }
    if (stage_index == 2U) {
        // Stage 3: Iron Fortress — bastion barrels, courtyard crates, sandbags, outpost towers.
        return {
            {PropKind::ExplosiveBarrel, cell_center(7U, 5U)},
            {PropKind::ExplosiveBarrel, cell_center(18U, 5U)},
            {PropKind::ExplosiveBarrel, cell_center(8U, 11U)},
            {PropKind::ExplosiveBarrel, cell_center(17U, 11U)},
            {PropKind::ExplosiveBarrel, cell_center(8U, 17U)},
            {PropKind::ExplosiveBarrel, cell_center(17U, 17U)},
            {PropKind::SupplyCrate, cell_center(4U, 8U)},
            {PropKind::SupplyCrate, cell_center(21U, 8U)},
            {PropKind::SupplyCrate, cell_center(11U, 12U)},
            {PropKind::SupplyCrate, cell_center(14U, 12U)},
            {PropKind::SandbagBarricade, cell_center(11U, 9U)},
            {PropKind::SandbagBarricade, cell_center(14U, 9U)},
            {PropKind::SandbagBarricade, cell_center(11U, 15U)},
            {PropKind::SandbagBarricade, cell_center(14U, 15U)},
            {PropKind::WatchTower, cell_center(4U, 14U)},
            {PropKind::WatchTower, cell_center(21U, 14U)},
        };
    }
    // Stage 4: Colossus Pursuit — paired chain-reaction barrels along kiting lanes,
    // smashable crates/sandbags across midfield, and 5 dramatic watchtowers!
    return {
        // Paired barrels on West and East kiting lanes (distance 16 <= 30 blast radius for chain blasts!)
        {PropKind::ExplosiveBarrel, cell_center(3U, 6U)},
        {PropKind::ExplosiveBarrel, cell_center(3U, 8U)},
        {PropKind::ExplosiveBarrel, cell_center(22U, 6U)},
        {PropKind::ExplosiveBarrel, cell_center(22U, 8U)},
        {PropKind::ExplosiveBarrel, cell_center(3U, 16U)},
        {PropKind::ExplosiveBarrel, cell_center(22U, 16U)},
        {PropKind::ExplosiveBarrel, cell_center(8U, 14U)},
        {PropKind::ExplosiveBarrel, cell_center(17U, 14U)},
        // Smashable supply crates along central chase corridors.
        {PropKind::SupplyCrate, cell_center(12U, 9U)},
        {PropKind::SupplyCrate, cell_center(13U, 14U)},
        {PropKind::SupplyCrate, cell_center(8U, 20U)},
        {PropKind::SupplyCrate, cell_center(17U, 20U)},
        {PropKind::SupplyCrate, cell_center(12U, 19U)},
        // Sandbag barricades across midfield lanes.
        {PropKind::SandbagBarricade, cell_center(10U, 9U)},
        {PropKind::SandbagBarricade, cell_center(15U, 9U)},
        {PropKind::SandbagBarricade, cell_center(6U, 12U)},
        {PropKind::SandbagBarricade, cell_center(19U, 12U)},
        // Tall tactical watchtowers framing the pursuit yard (+ one midfield tower).
        {PropKind::WatchTower, cell_center(2U, 3U)},
        {PropKind::WatchTower, cell_center(23U, 3U)},
        {PropKind::WatchTower, cell_center(2U, 18U)},
        {PropKind::WatchTower, cell_center(23U, 18U)},
        {PropKind::WatchTower, cell_center(10U, 15U)},
    };
}

[[nodiscard]] std::vector<TankKind> build_wave(wope::u32 stage_index) {
    std::vector<TankKind> wave{};
    if (stage_index == 0U) {
        wave = {
            TankKind::Basic, TankKind::Basic, TankKind::Basic, TankKind::Fast,
            TankKind::Basic, TankKind::Basic, TankKind::Fast,  TankKind::Power,
            TankKind::Basic, TankKind::Fast,  TankKind::Basic, TankKind::Basic,
        };
    } else if (stage_index == 1U) {
        wave = {
            TankKind::Basic, TankKind::Fast,  TankKind::Basic, TankKind::Power,
            TankKind::Fast,  TankKind::Basic, TankKind::Armor, TankKind::Fast,
            TankKind::Basic, TankKind::Power, TankKind::Fast,  TankKind::Basic,
            TankKind::Power, TankKind::Fast,  TankKind::Basic, TankKind::Armor,
        };
    } else if (stage_index == 2U) {
        wave = {
            TankKind::Fast,  TankKind::Power, TankKind::Armor, TankKind::Fast,
            TankKind::Power, TankKind::Armor, TankKind::Fast,  TankKind::Power,
            TankKind::Basic, TankKind::Armor, TankKind::Fast,  TankKind::Power,
            TankKind::Armor, TankKind::Fast,  TankKind::Power, TankKind::Armor,
            TankKind::Fast,  TankKind::Power, TankKind::Armor, TankKind::Power,
        };
    } else {
        // Stage 4: Colossus Pursuit — small fast escort alongside the Giant Colossus!
        wave = {
            TankKind::Fast,
            TankKind::Basic,
            TankKind::Fast,
            TankKind::Power,
        };
    }
    return wave;
}

}  // namespace

StageTheme3D stage_theme(wope::u32 stage_index) noexcept {
    const wope::u32 idx = stage_index % kStageCount;
    if (idx == 1U) {
        // Stage 2: River Crossing — crisp daylight valley & sunlit slate.
        return StageTheme3D{
            .atmosphere =
                wope::Atmosphere3D{
                    .sky_top = {26U, 42U, 66U, 255U},
                    .sky_bottom = {58U, 82U, 108U, 255U},
                    .light =
                        wope::DirectionalLight3D{
                            .direction = {-0.38F, 0.86F, 0.34F},
                            .sun_color = {255U, 252U, 238U, 255U},
                            .sky_ambient = {144U, 174U, 206U, 255U},
                            .ground_ambient = {62U, 72U, 80U, 255U},
                            .ambient_strength = 0.46F,
                            .diffuse_strength = 0.72F,
                            .fog_color = {46U, 66U, 92U, 255U},
                            .fog_start = 46.0F,
                            .fog_end = 94.0F,
                            .enable_fog = true,
                        },
                },
            .ground_tint = {196U, 206U, 212U, 255U},
            .border_tint = {138U, 156U, 168U, 255U},
            .brick_tint = {255U, 246U, 236U, 255U},
            .steel_tint = {236U, 248U, 255U, 255U},
        };
    }
    if (idx == 2U) {
        // Stage 3: Iron Fortress — dramatic twilight bastion with steel-blue rim light.
        return StageTheme3D{
            .atmosphere =
                wope::Atmosphere3D{
                    .sky_top = {14U, 18U, 30U, 255U},
                    .sky_bottom = {36U, 42U, 62U, 255U},
                    .light =
                        wope::DirectionalLight3D{
                            .direction = {0.42F, 0.80F, 0.42F},
                            .sun_color = {238U, 240U, 255U, 255U},
                            .sky_ambient = {118U, 138U, 184U, 255U},
                            .ground_ambient = {54U, 52U, 68U, 255U},
                            .ambient_strength = 0.48F,
                            .diffuse_strength = 0.72F,
                            .fog_color = {26U, 32U, 48U, 255U},
                            .fog_start = 44.0F,
                            .fog_end = 92.0F,
                            .enable_fog = true,
                        },
                },
            .ground_tint = {166U, 176U, 198U, 255U},
            .border_tint = {120U, 132U, 158U, 255U},
            .brick_tint = {244U, 224U, 216U, 255U},
            .steel_tint = {228U, 240U, 255U, 255U},
        };
    }
    if (idx == 3U) {
        // Stage 4: Colossus Pursuit — stormy industrial crimson-twilight siege yard.
        return StageTheme3D{
            .atmosphere =
                wope::Atmosphere3D{
                    .sky_top = {18U, 12U, 24U, 255U},
                    .sky_bottom = {58U, 30U, 38U, 255U},
                    .light =
                        wope::DirectionalLight3D{
                            .direction = {-0.46F, 0.74F, 0.48F},
                            .sun_color = {255U, 210U, 178U, 255U},
                            .sky_ambient = {114U, 118U, 164U, 255U},
                            .ground_ambient = {78U, 44U, 48U, 255U},
                            .ambient_strength = 0.44F,
                            .diffuse_strength = 0.78F,
                            .fog_color = {42U, 24U, 34U, 255U},
                            .fog_start = 42.0F,
                            .fog_end = 88.0F,
                            .enable_fog = true,
                        },
                },
            .ground_tint = {172U, 162U, 170U, 255U},
            .border_tint = {132U, 114U, 124U, 255U},
            .brick_tint = {246U, 214U, 198U, 255U},
            .steel_tint = {216U, 224U, 242U, 255U},
        };
    }

    // Stage 1: Classic Arena — warm golden-hour military courtyard.
    return StageTheme3D{
        .atmosphere =
            wope::Atmosphere3D{
                .sky_top = {22U, 24U, 34U, 255U},
                .sky_bottom = {52U, 48U, 58U, 255U},
                .light =
                    wope::DirectionalLight3D{
                        .direction = {0.36F, 0.84F, 0.40F},
                        .sun_color = {255U, 244U, 220U, 255U},
                        .sky_ambient = {142U, 152U, 176U, 255U},
                        .ground_ambient = {68U, 58U, 54U, 255U},
                        .ambient_strength = 0.46F,
                        .diffuse_strength = 0.74F,
                        .fog_color = {38U, 38U, 48U, 255U},
                        .fog_start = 46.0F,
                        .fog_end = 96.0F,
                        .enable_fog = true,
                    },
            },
        .ground_tint = {188U, 184U, 176U, 255U},
        .border_tint = {146U, 142U, 138U, 255U},
        .brick_tint = {255U, 248U, 240U, 255U},
        .steel_tint = {244U, 246U, 252U, 255U},
    };
}

StageDefinition load_stage(wope::u32 stage_index) {
    const wope::u32 idx = stage_index % kStageCount;
    const StageAscii* layout = &kStage1Layout;
    const char* name = "CLASSIC ARENA";
    if (idx == 1U) {
        layout = &kStage2Layout;
        name = "RIVER CROSSING";
    } else if (idx == 2U) {
        layout = &kStage3Layout;
        name = "IRON FORTRESS";
    } else if (idx == 3U) {
        layout = &kStage4Layout;
        name = "COLOSSUS PURSUIT";
    }

    StageDefinition def{};
    def.name = name;
    def.tiles.reserve(static_cast<wope::usize>(kGridSize) * kGridSize);
    def.enemy_wave = build_wave(idx);
    def.theme = stage_theme(idx);
    def.has_giant_enemy = (idx == 3U);

    for (wope::u32 ty = 0U; ty < kGridSize; ++ty) {
        const char* row = (*layout)[ty];
        for (wope::u32 tx = 0U; tx < kGridSize; ++tx) {
            TileType tile = TileType::Empty;
            switch (row[tx]) {
                case 'B':
                    tile = TileType::Brick;
                    break;
                case 'S':
                    tile = TileType::Steel;
                    break;
                case 'W':
                    tile = TileType::Water;
                    break;
                case 'I':
                    tile = TileType::Ice;
                    break;
                case 'E':
                    tile = TileType::EagleBase;
                    break;
                case 'F':
                    def.forest_positions.push_back(wope::Vec2{
                        static_cast<wope::f32>(tx * kSubTileSize),
                        static_cast<wope::f32>(ty * kSubTileSize),
                    });
                    tile = TileType::Empty;
                    break;
                default:
                    tile = TileType::Empty;
                    break;
            }
            def.tiles.push_back(static_cast<wope::u16>(tile));
        }
    }

    // Add destructible environment props, guarding against accidental tile overlap.
    const auto solid = build_tank_u_solid_flags();
    for (const auto& pp : build_stage_props(idx)) {
        const wope::u32 tx = static_cast<wope::u32>(pp.sim_pos.x / static_cast<wope::f32>(kSubTileSize));
        const wope::u32 ty = static_cast<wope::u32>(pp.sim_pos.y / static_cast<wope::f32>(kSubTileSize));
        if (tx < kGridSize && ty < kGridSize) {
            const wope::u16 t = def.tiles[static_cast<wope::usize>(ty) * kGridSize + tx];
            if (t < solid.size() && solid[t] == 0U) {
                def.props.push_back(pp);
            }
        }
    }

    return def;
}

std::vector<wope::u8> build_tank_u_solid_flags() {
    std::vector<wope::u8> solid(static_cast<wope::usize>(TileType::Count), 0U);
    solid[static_cast<wope::usize>(TileType::Brick)] = 1U;
    solid[static_cast<wope::usize>(TileType::Steel)] = 1U;
    solid[static_cast<wope::usize>(TileType::Water)] = 1U;
    solid[static_cast<wope::usize>(TileType::EagleBase)] = 1U;
    return solid;
}

void set_eagle_fortress_tiles(wope::components::TilemapComponent& map, TileType wall_tile) {
    static constexpr std::array<std::array<wope::i32, 2>, 8> kFortressCells = {{
        {{11, 23}}, {{12, 23}}, {{13, 23}}, {{14, 23}},
        {{11, 24}}, {{14, 24}},
        {{11, 25}}, {{14, 25}},
    }};

    const wope::u16 raw_id = static_cast<wope::u16>(wall_tile);
    for (const auto& cell : kFortressCells) {
        if (map.in_bounds(cell[0], cell[1])) {
            const wope::usize idx = static_cast<wope::usize>(cell[1]) * map.width +
                                    static_cast<wope::usize>(cell[0]);
            if (idx < map.tiles.size()) {
                map.tiles[idx] = raw_id;
            }
        }
    }
}

}  // namespace tank_u_3d
