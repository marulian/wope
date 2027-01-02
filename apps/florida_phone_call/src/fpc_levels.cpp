#include "fpc_levels.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string_view>

namespace florida_phone_call {

namespace {

inline constexpr std::array<LevelMetadata, kLevelCount> kLevelMetadata = {{
    LevelMetadata{
        .level_index = 0U,
        .code_name = "STAGE 1: NEON MOTEL",
        .address = "1420 OCEAN DRIVE - ROOM 204",
        .caller_name = "FRONT DESK LINE 1",
        .briefing_line1 = "HI, THIS IS THE SUNSET MOTEL FRONT DESK.",
        .briefing_line2 = "NOISY GUESTS ON FLOOR 2 NEED CHECKING OUT.",
        .briefing_line3 = "GRAB YOUR BAT. LEAVE ZERO WITNESSES.",
        .is_boss_level = false,
        .par_time_sec = 45.0F,
        .target_score_a = 4200U,
        .target_score_s = 7000U,
        .accent_primary = palette::kNeonPink,
        .accent_secondary = palette::kNeonCyan,
    },
    LevelMetadata{
        .level_index = 1U,
        .code_name = "STAGE 2: PALM CLUB",
        .address = "880 COLLINS AVE - VIP LOUNGE",
        .caller_name = "MIAMI SYNTH LINE",
        .briefing_line1 = "HEY PAL, YOUR VIP PASS IS AT THE DOOR.",
        .briefing_line2 = "BOUNCERS PACK 12G BEHIND THE NEON BAR.",
        .briefing_line3 = "CLEAR THE DANCE FLOOR BEFORE LAST CALL.",
        .is_boss_level = false,
        .par_time_sec = 55.0F,
        .target_score_a = 6500U,
        .target_score_s = 10500U,
        .accent_primary = palette::kNeonMagenta,
        .accent_secondary = palette::kPalmTeal,
    },
    LevelMetadata{
        .level_index = 2U,
        .code_name = "STAGE 3: BAYSIDE VILLA",
        .address = "310 BISCAYNE BAY - CARTEL DOCK",
        .caller_name = "ANONYMOUS CALLER",
        .briefing_line1 = "YOUR PACKAGE FOR THE BAYSIDE VILLA IS IN.",
        .briefing_line2 = "HEAVY ENFORCERS PATROL THE PALM COURTYARD.",
        .briefing_line3 = "USE FRAGS ON THE GLASS HALLS. HIT FAST.",
        .is_boss_level = false,
        .par_time_sec = 65.0F,
        .target_score_a = 8500U,
        .target_score_s = 13500U,
        .accent_primary = palette::kSunsetOrange,
        .accent_secondary = palette::kNeonCyan,
    },
    LevelMetadata{
        .level_index = 3U,
        .code_name = "STAGE 4: PENTHOUSE ZERO",
        .address = "ROOFTOP HELIPAD - 42ND FLOOR",
        .caller_name = "EL COMANDANTE",
        .briefing_line1 = "YOU MADE IT TO MY ROOFTOP, GRINGO.",
        .briefing_line2 = "MEET MY RPG-87 ON THE HELIPAD AT MIDNIGHT.",
        .briefing_line3 = "USE THE PILLARS FOR COVER. END THE CALL.",
        .is_boss_level = true,
        .par_time_sec = 75.0F,
        .target_score_a = 7000U,
        .target_score_s = 11500U,
        .accent_primary = palette::kDangerRed,
        .accent_secondary = palette::kAcidYellow,
    },
}};

[[nodiscard]] constexpr wope::f32 safe_tile_size(wope::u32 tile_size) noexcept {
    return static_cast<wope::f32>(tile_size > 0U ? tile_size : kTileSize);
}

[[nodiscard]] bool is_tile_blocking_for_channel(const LevelGrid& level, wope::i32 tx, wope::i32 ty,
                                                RaycastChannel channel) noexcept {
    switch (channel) {
        case RaycastChannel::Vision:
            return level.is_tile_blocking_vision(tx, ty);
        case RaycastChannel::Bullet:
            return level.is_tile_solid_for_bullets(tx, ty);
        case RaycastChannel::Movement:
            return level.is_tile_solid_for_movement(tx, ty);
        default:
            return true;
    }
}

[[nodiscard]] TileType decode_tile_char(char ch) noexcept {
    switch (ch) {
        case '#':
            return TileType::WallOuter;
        case 'N':
            return TileType::WallNeonTrim;
        case 'W':
            return TileType::WallInterior;
        case 'G':
            return TileType::GlassWindow;
        case 'g':
            return TileType::GlassShattered;
        case 'L':
            return TileType::LowCover;
        case '=':
        case '|':
            return TileType::DoorFrame;
        case '.':
            return TileType::Asphalt;
        case ',':
            return TileType::Sidewalk;
        case ':':
            return TileType::FloorNeonTile;
        case 'c':
            return TileType::FloorCarpet;
        case 'w':
            return TileType::FloorWood;
        case 's':
            return TileType::FloorConcrete;
        case 'H':
            return TileType::HazardStripe;
        case 'P':
            return TileType::PhoneBooth;
        case 'E':
            return TileType::ExitZone;
        default:
            return TileType::Void;
    }
}

template <wope::usize Rows>
void parse_ascii_grid(LevelGrid& level, const std::array<std::string_view, Rows>& rows) {
    const wope::u32 height = static_cast<wope::u32>(Rows);
    const wope::u32 width = (Rows > 0U) ? static_cast<wope::u32>(rows[0].size()) : 0U;

    level.width_tiles = width;
    level.height_tiles = height;
    level.tile_size = kTileSize;
    level.tiles.assign(static_cast<wope::usize>(width) * static_cast<wope::usize>(height),
                       TileType::Void);
    level.doors.clear();

    wope::i32 exit_min_x = std::numeric_limits<wope::i32>::max();
    wope::i32 exit_min_y = std::numeric_limits<wope::i32>::max();
    wope::i32 exit_max_x = std::numeric_limits<wope::i32>::min();
    wope::i32 exit_max_y = std::numeric_limits<wope::i32>::min();
    bool has_exit = false;
    bool has_phone = false;

    for (wope::u32 y = 0U; y < height; ++y) {
        const std::string_view row = rows[y];
        const wope::u32 row_len = static_cast<wope::u32>(row.size());
        for (wope::u32 x = 0U; x < width; ++x) {
            const char ch = (x < row_len) ? row[x] : '#';
            const TileType tile = decode_tile_char(ch);
            const auto tx = static_cast<wope::i32>(x);
            const auto ty = static_cast<wope::i32>(y);
            level.set_tile(tx, ty, tile);

            if (ch == '=') {
                level.doors.push_back(DoorSpawnSpec{
                    .tile_x = tx,
                    .tile_y = ty,
                    .horizontal = true,
                    .locked = false,
                });
            } else if (ch == '|') {
                level.doors.push_back(DoorSpawnSpec{
                    .tile_x = tx,
                    .tile_y = ty,
                    .horizontal = false,
                    .locked = false,
                });
            } else if (ch == 'P' && !has_phone) {
                level.phone_pos = level.tile_center(tx, ty);
                has_phone = true;
            } else if (ch == 'E') {
                exit_min_x = std::min(exit_min_x, tx);
                exit_min_y = std::min(exit_min_y, ty);
                exit_max_x = std::max(exit_max_x, tx);
                exit_max_y = std::max(exit_max_y, ty);
                has_exit = true;
            }
        }
    }

    if (has_exit) {
        const wope::f32 ts = safe_tile_size(level.tile_size);
        const wope::f32 rx = static_cast<wope::f32>(exit_min_x) * ts;
        const wope::f32 ry = static_cast<wope::f32>(exit_min_y) * ts;
        const wope::f32 rw = static_cast<wope::f32>(exit_max_x - exit_min_x + 1) * ts;
        const wope::f32 rh = static_cast<wope::f32>(exit_max_y - exit_min_y + 1) * ts;
        level.exit_zone_rect = wope::RectF{rx, ry, rw, rh};
        level.exit_car_pos = wope::Vec2{rx + rw * 0.5F, ry + rh * 0.5F};
    }
}

[[nodiscard]] EnemySpawnSpec make_enemy(wope::i32 tx, wope::i32 ty, EnemyArchetype archetype,
                                        wope::f32 facing_rad, bool has_patrol = false,
                                        wope::i32 patrol_tx = 0, wope::i32 patrol_ty = 0) noexcept {
    WeaponType weapon = WeaponType::Bat;
    switch (archetype) {
        case EnemyArchetype::BatThug:
            weapon = WeaponType::Bat;
            break;
        case EnemyArchetype::PistolMobster:
            weapon = WeaponType::Pistol;
            break;
        case EnemyArchetype::ShotgunEnforcer:
            weapon = WeaponType::Shotgun;
            break;
        case EnemyArchetype::RocketBoss:
            weapon = WeaponType::BossRocketLauncher;
            break;
        default:
            weapon = WeaponType::Bat;
            break;
    }
    return EnemySpawnSpec{
        .tile_x = tx,
        .tile_y = ty,
        .archetype = archetype,
        .weapon = weapon,
        .facing_angle_rad = facing_rad,
        .patrol_tile_x = has_patrol ? patrol_tx : tx,
        .patrol_tile_y = has_patrol ? patrol_ty : ty,
        .has_patrol = has_patrol,
    };
}

[[nodiscard]] PickupSpawnSpec make_weapon_pickup(wope::i32 tx, wope::i32 ty, WeaponType weapon,
                                                 wope::i32 ammo_override = -1) noexcept {
    return PickupSpawnSpec{
        .tile_x = tx,
        .tile_y = ty,
        .weapon = weapon,
        .ammo_override = ammo_override,
        .is_grenade_pack = false,
        .grenade_count = 0,
    };
}

[[nodiscard]] PickupSpawnSpec make_grenade_pickup(wope::i32 tx, wope::i32 ty,
                                                  wope::i32 count = 1) noexcept {
    return PickupSpawnSpec{
        .tile_x = tx,
        .tile_y = ty,
        .weapon = WeaponType::Grenade,
        .ammo_override = -1,
        .is_grenade_pack = true,
        .grenade_count = count,
    };
}

[[nodiscard]] PropMarkerSpec make_prop(wope::i32 tx, wope::i32 ty, PropMarkerKind kind,
                                       wope::Color accent) noexcept {
    return PropMarkerSpec{
        .tile_x = tx,
        .tile_y = ty,
        .kind = kind,
        .accent = accent,
    };
}

// =============================================================================
// Level 0 (Stage 1): Neon Motel / Apartment Raid (32 x 24)
// =============================================================================
[[nodiscard]] LevelGrid build_level_0() {
    constexpr std::array<std::string_view, 24> kLayout = {{
        "NNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNN",  // 00
        "#...,,NccccccWwwwwwwwW:::::::::#",  // 01
        "#...,,NccccccWwwwwwwwW::LLLL:::#",  // 02
        "#...,,NccLLcc|wwwwwww|:::::::::#",  // 03
        "#...,,NccccccWwwwLwwwW:::::::::#",  // 04
        "#...,,NccccccWwwwwwwwW::LLLL:::#",  // 05
        "#...,,NWWGGW=WWWW=WWWWWWGGWW=WW#",  // 06
        "#...,,N::::::::::::::::::::::::#",  // 07
        "#...,,N::wwwwwwwwwwwwwwwwwww:::#",  // 08
        "#...,,NWWW=WWWWGGWWWWWWWW=WWWWW#",  // 09
        "#...,,G::::::WwwwwwwwWccccccccc#",  // 10
        "#...,,N::LL::|wwwwwww|ccLLccccc#",  // 11
        "#...,,|::::::WwwwwwwwWccccccccc#",  // 12
        "#...,PN::LL::WwwwwwwwWccLLccccc#",  // 13
        "#...,,G::::::WwwwwwwwWccccccccc#",  // 14
        "#...,,NWWW=WWWWWW=WWWWWWGGWW=WW#",  // 15
        "#...,,NccccccWcccccccWsssssssss#",  // 16
        "#EEE,,NccLLccWcccccccWssLLsssss#",  // 17
        "#EEE,,Gcccccc|ccccccc|sssssssss#",  // 18
        "#EEE,,NccccccWccLLcccWsssssssss#",  // 19
        "#EEE,,NccccccWcccccccWsssssssss#",  // 20
        "#...,,NccccccWcccccccWsssssssss#",  // 21
        "#...,,NccccccWcccccccWsssssssss#",  // 22
        "NNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNN",  // 23
    }};

    LevelGrid level{};
    level.metadata = kLevelMetadata[0];
    parse_ascii_grid(level, kLayout);

    level.player_spawn = level.tile_center(4, 19);
    level.player_facing_rad = -wope::kPi * 0.5F;
    level.player_starting_weapon = WeaponType::Bat;
    level.player_starting_grenades = 2;

    // 10 enemies: 5 Bat Thugs + 5 Pistol Mobsters distributed across tight rooms and corridors.
    level.enemies = {
        // Lobby & central corridor
        make_enemy(11, 12, EnemyArchetype::BatThug, wope::kPi, true, 11, 14),
        make_enemy(17, 12, EnemyArchetype::PistolMobster, wope::kPi, true, 17, 10),
        // North hallway patrol
        make_enemy(18, 7, EnemyArchetype::PistolMobster, wope::kPi, true, 9, 7),
        // North wing rooms (201, 202, NE Lounge)
        make_enemy(9, 2, EnemyArchetype::BatThug, wope::kPi * 0.5F, true, 11, 4),
        make_enemy(17, 2, EnemyArchetype::PistolMobster, wope::kPi * 0.5F, false),
        make_enemy(27, 3, EnemyArchetype::PistolMobster, wope::kPi, true, 24, 3),
        make_enemy(29, 4, EnemyArchetype::BatThug, wope::kPi, false),
        // East middle suite
        make_enemy(27, 12, EnemyArchetype::BatThug, wope::kPi, true, 24, 12),
        // South wing (Rooms 101, 102, SE Storage)
        make_enemy(10, 20, EnemyArchetype::BatThug, 0.0F, true, 8, 20),
        make_enemy(18, 21, EnemyArchetype::PistolMobster, -wope::kPi * 0.5F, true, 15, 17),
        make_enemy(27, 19, EnemyArchetype::PistolMobster, wope::kPi, true, 25, 21),
    };

    // Pickups: bats, pistols, and grenades placed in approachable sightlines & side rooms.
    level.pickups = {
        make_weapon_pickup(8, 12, WeaponType::Pistol),
        make_weapon_pickup(8, 19, WeaponType::Bat),
        make_grenade_pickup(19, 17, 2),
        make_weapon_pickup(11, 2, WeaponType::Pistol),
        make_weapon_pickup(23, 10, WeaponType::Pistol),
        make_grenade_pickup(29, 2, 2),
        make_weapon_pickup(28, 21, WeaponType::Bat),
    };

    // Atmospheric neon Miami props.
    level.props = {
        make_prop(5, 13, PropMarkerKind::Phone, palette::kNeonCyan),
        make_prop(2, 18, PropMarkerKind::ExitCar, palette::kNeonPink),
        make_prop(6, 9, PropMarkerKind::NeonSign, palette::kNeonPink),
        make_prop(6, 15, PropMarkerKind::NeonSign, palette::kNeonCyan),
        make_prop(4, 3, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(4, 8, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(4, 22, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(25, 2, PropMarkerKind::ClubTable, palette::kNeonMagenta),
        make_prop(25, 5, PropMarkerKind::ClubTable, palette::kNeonCyan),
        make_prop(29, 17, PropMarkerKind::CrateProp, palette::kSunsetOrange),
        make_prop(29, 22, PropMarkerKind::CrateProp, palette::kSunsetOrange),
    };

    return level;
}

// =============================================================================
// Level 1 (Stage 2): Neon Palms Nightclub (36 x 26)
// =============================================================================
[[nodiscard]] LevelGrid build_level_1() {
    constexpr std::array<std::string_view, 26> kLayout = {{
        "NNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNN",  // 00
        "#wwwwwwwwwwwWssssssssssWccccccccccc#",  // 01
        "#wLLwwwwwwwwWssLLssssssWccLLccccccc#",  // 02
        "#wwwwwwwwwww|ssssssssss|ccccccccccc#",  // 03
        "#wwwwwwLLwwwWssssssssssWccccccLLccc#",  // 04
        "#wwwwwwwwwwwWssssssssssWccccccccccc#",  // 05
        "#wwwwwwwwwwwWssssssssssWccccccccccc#",  // 06
        "#WWWW=WWWWGGWWWW=WWWWGGWWWW=WWWWWWW#",  // 07
        "#wwwwwwwwwwwW::::::::::Wccccccccccc#",  // 08
        "#ww:::::::ww|::LLLLLL::|cccLLLLcccc#",  // 09
        "#ww:LLLL::wwG::::::::::Gccccccccccc#",  // 10
        "#ww:L:::::wwG::::::::::Gccccccccccc#",  // 11
        "#ww:L:::::wwG::::::::::GcccLLLLcccc#",  // 12
        "#ww:L:::::wwG::::::::::Gccccccccccc#",  // 13
        "#ww:LLLL::wwW::::::::::WWWW=WWGGWWW#",  // 14
        "#ww:::::::wwW::::::::::Gccccccccccc#",  // 15
        "#ww:::::::ww|::wwwwww::|cccLLLLcccc#",  // 16
        "#wwwwwwwwwwwW::wLLLLw::Gccccccccccc#",  // 17
        "#wwwwwwwwwwwW::wwwwww::Wccccccccccc#",  // 18
        "#wwwwwwwwwwwW::wwwwww::Wccccccccccc#",  // 19
        "#NNNN=NNNGGGNNNNGG=GGNNNNNGGGNNNNNN#",  // 20
        "#,,,,,,,,,,P,,,,,,,,,,,,,,,,,,,,,,,#",  // 21
        "#EEEE..............................#",  // 22
        "#EEEE..............................#",  // 23
        "#EEEE..............................#",  // 24
        "NNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNN",  // 25
    }};

    LevelGrid level{};
    level.metadata = kLevelMetadata[1];
    parse_ascii_grid(level, kLayout);

    level.player_spawn = level.tile_center(10, 22);
    level.player_facing_rad = -wope::kPi * 0.5F;
    level.player_starting_weapon = WeaponType::Bat;
    level.player_starting_grenades = 2;

    // 14 enemies: Bat Thugs, Pistol Mobsters, and Shotgun Enforcers.
    level.enemies = {
        // Entry vestibule & coat check
        make_enemy(17, 18, EnemyArchetype::BatThug, wope::kPi * 0.5F, true, 14, 18),
        make_enemy(21, 18, EnemyArchetype::PistolMobster, wope::kPi * 0.5F, false),
        // West Main Bar (behind and in front of LowCover counter)
        make_enemy(6, 12, EnemyArchetype::ShotgunEnforcer, 0.0F, true, 6, 15),
        make_enemy(9, 10, EnemyArchetype::PistolMobster, wope::kPi * 0.5F, true, 9, 16),
        make_enemy(3, 17, EnemyArchetype::BatThug, 0.0F, false),
        // Central Glowing Dance Floor
        make_enemy(15, 12, EnemyArchetype::BatThug, wope::kPi * 0.5F, true, 20, 12),
        make_enemy(20, 14, EnemyArchetype::PistolMobster, wope::kPi * 0.5F, true, 15, 14),
        make_enemy(18, 10, EnemyArchetype::PistolMobster, wope::kPi * 0.5F, false),
        // East Glass VIP Booths (south & north)
        make_enemy(29, 17, EnemyArchetype::ShotgunEnforcer, wope::kPi, true, 26, 17),
        make_enemy(31, 11, EnemyArchetype::PistolMobster, wope::kPi, true, 27, 11),
        make_enemy(32, 8, EnemyArchetype::BatThug, wope::kPi, false),
        // Backstage & Manager Wing
        make_enemy(5, 4, EnemyArchetype::PistolMobster, wope::kPi * 0.5F, true, 9, 5),
        make_enemy(17, 4, EnemyArchetype::ShotgunEnforcer, wope::kPi * 0.5F, true, 20, 4),
        make_enemy(29, 4, EnemyArchetype::ShotgunEnforcer, wope::kPi, true, 26, 5),
    };

    // Varied arsenal: bat, pistols, shotguns, grenades.
    level.pickups = {
        make_weapon_pickup(14, 19, WeaponType::Pistol),
        make_weapon_pickup(7, 12, WeaponType::Shotgun),
        make_grenade_pickup(2, 11, 2),
        make_weapon_pickup(14, 10, WeaponType::Bat),
        make_weapon_pickup(32, 18, WeaponType::Shotgun),
        make_grenade_pickup(26, 13, 2),
        make_weapon_pickup(3, 5, WeaponType::Pistol),
        make_grenade_pickup(19, 2, 2),
        make_weapon_pickup(32, 2, WeaponType::Shotgun),
    };

    // Nightclub props: phone, exit car, neon signs, speaker stacks, club tables, palm trees.
    level.props = {
        make_prop(11, 21, PropMarkerKind::Phone, palette::kNeonCyan),
        make_prop(3, 23, PropMarkerKind::ExitCar, palette::kNeonMagenta),
        make_prop(15, 20, PropMarkerKind::NeonSign, palette::kNeonPink),
        make_prop(21, 20, PropMarkerKind::NeonSign, palette::kNeonCyan),
        make_prop(13, 8, PropMarkerKind::SpeakerStack, palette::kNeonPink),
        make_prop(22, 8, PropMarkerKind::SpeakerStack, palette::kNeonCyan),
        make_prop(13, 15, PropMarkerKind::SpeakerStack, palette::kNeonCyan),
        make_prop(22, 15, PropMarkerKind::SpeakerStack, palette::kNeonPink),
        make_prop(28, 9, PropMarkerKind::ClubTable, palette::kNeonMagenta),
        make_prop(28, 12, PropMarkerKind::ClubTable, palette::kNeonPink),
        make_prop(28, 16, PropMarkerKind::ClubTable, palette::kNeonCyan),
        make_prop(8, 21, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(25, 21, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(33, 21, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(14, 2, PropMarkerKind::CrateProp, palette::kSunsetOrange),
    };

    return level;
}

// =============================================================================
// Level 2 (Stage 3): Bayside Compound / Cartel Villa (40 x 28)
// =============================================================================
[[nodiscard]] LevelGrid build_level_2() {
    constexpr std::array<std::string_view, 28> kLayout = {{
        "NNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNN",  // 00
        "#...,,NsssssssWccccccccccccWsssssssssss#",  // 01
        "#...,,NssLLsss|cccccccccccc|ssLLsssssss#",  // 02
        "#...,,NsssssssWccccLLccccccWsssssssssss#",  // 03
        "#...,,NsssssssWccccccccccccWssssssLLsss#",  // 04
        "#...,,|sssssssWGGWW=WWWGGWWWWW=WWWWGGWW#",  // 05
        "#...,,NsssssssW,,,,,,,,,,,,Wsssssssssss#",  // 06
        "#...,,NsssssssG,,LL,,,,LL,,Gsssssssssss#",  // 07
        "#...,,NWWW=WWWW,,,,,,,,,,,,Wsssssssssss#",  // 08
        "#...,,N:::::::W,,::::::::,,WWWW=WWWGGWW#",  // 09
        "#...,,G:::::::|,,:LLLLLL:,,|ccccccccccc#",  // 10
        "#...,PN::LL:::W,,::::::::,,Wccccccccccc#",  // 11
        "#EEE,,N:::::::G,,:L::::L:,,GccLLcccLLcc#",  // 12
        "#EEE,,|:::::::G,,:L::::L:,,Gccccccccccc#",  // 13
        "#EEE,,N:::::::G,,:L::::L:,,Gccccccccccc#",  // 14
        "#EEE,,N::LL:::W,,::::::::,,WccLLcccLLcc#",  // 15
        "#...,,G:::::::|,,:LLLLLL:,,|ccccccccccc#",  // 16
        "#...,,N:::::::W,,::::::::,,Wccccccccccc#",  // 17
        "#...,,NWWW=WWWW,,,,,,,,,,,,WWWW=WWWGGWW#",  // 18
        "#...,,NsssssssG,,LL,,,,LL,,Wwwwwwwwwwww#",  // 19
        "#...,,NsssssssW,,,,,,,,,,,,|wwLLwwwwwww#",  // 20
        "#...,,NssLLsssWGGWW=WWWGGWWWwwwwwwwwwww#",  // 21
        "#...,,|sssssssWwwwwwwwwwwwwWwwwwwwLLwww#",  // 22
        "#...,,NsssssssWwwwwLLwwwwwwWwwwwwwwwwww#",  // 23
        "#...,,NssLLsss|wwwwwwwwwwww|wwwwwwwwwww#",  // 24
        "#...,,NsssssssWwwwwwwwwwwwwWwwwwwwwwwww#",  // 25
        "#...,,NsssssssWwwwwwwwwwwwwWwwwwwwwwwww#",  // 26
        "NNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNN",  // 27
    }};

    LevelGrid level{};
    level.metadata = kLevelMetadata[2];
    parse_ascii_grid(level, kLayout);

    level.player_spawn = level.tile_center(4, 14);
    level.player_facing_rad = 0.0F;
    level.player_starting_weapon = WeaponType::Bat;
    level.player_starting_grenades = 3;

    // 18 enemies: heavy cartel resistance across guardhouses, palm courtyard, galleries, and sanctum.
    level.enemies = {
        // West Wing: NW Guardhouse, Central Foyer, SW Dock Warehouse
        make_enemy(10, 4, EnemyArchetype::PistolMobster, wope::kPi, true, 10, 6),
        make_enemy(12, 2, EnemyArchetype::BatThug, wope::kPi, false),
        make_enemy(11, 13, EnemyArchetype::BatThug, wope::kPi, true, 11, 10),
        make_enemy(12, 16, EnemyArchetype::PistolMobster, wope::kPi, false),
        make_enemy(10, 20, EnemyArchetype::ShotgunEnforcer, wope::kPi, true, 10, 23),
        make_enemy(12, 25, EnemyArchetype::BatThug, wope::kPi, false),
        // Central Palm Courtyard (open sightlines + planters)
        make_enemy(17, 13, EnemyArchetype::PistolMobster, wope::kPi, true, 17, 8),
        make_enemy(24, 13, EnemyArchetype::ShotgunEnforcer, wope::kPi, true, 24, 18),
        make_enemy(20, 8, EnemyArchetype::BatThug, wope::kPi * 0.5F, true, 23, 8),
        make_enemy(20, 18, EnemyArchetype::PistolMobster, -wope::kPi * 0.5F, true, 17, 18),
        // North & South Flanking Galleries (grenade choke corridors)
        make_enemy(19, 2, EnemyArchetype::ShotgunEnforcer, wope::kPi, true, 24, 2),
        make_enemy(25, 4, EnemyArchetype::PistolMobster, wope::kPi, false),
        make_enemy(19, 25, EnemyArchetype::ShotgunEnforcer, wope::kPi, true, 24, 25),
        make_enemy(25, 22, EnemyArchetype::BatThug, wope::kPi, false),
        // East Cartel Inner Sanctum (NE Armory, E Command Hall, SE Vault Lounge)
        make_enemy(33, 3, EnemyArchetype::ShotgunEnforcer, wope::kPi, true, 30, 6),
        make_enemy(36, 7, EnemyArchetype::PistolMobster, wope::kPi, false),
        make_enemy(33, 13, EnemyArchetype::ShotgunEnforcer, wope::kPi, true, 36, 13),
        make_enemy(31, 16, EnemyArchetype::PistolMobster, wope::kPi, false),
        make_enemy(34, 23, EnemyArchetype::PistolMobster, wope::kPi, true, 30, 23),
    };

    // Tactical weapon & grenade pickups throughout the villa.
    level.pickups = {
        make_weapon_pickup(8, 13, WeaponType::Pistol),
        make_weapon_pickup(8, 6, WeaponType::Shotgun),
        make_grenade_pickup(8, 25, 2),
        make_weapon_pickup(20, 13, WeaponType::Shotgun),
        make_grenade_pickup(16, 6, 2),
        make_weapon_pickup(22, 4, WeaponType::Pistol),
        make_weapon_pickup(22, 22, WeaponType::Shotgun),
        make_grenade_pickup(37, 2, 2),
        make_weapon_pickup(37, 13, WeaponType::Pistol),
        make_weapon_pickup(37, 25, WeaponType::Bat),
    };

    // Cartel villa & palm courtyard props.
    level.props = {
        make_prop(5, 11, PropMarkerKind::Phone, palette::kNeonCyan),
        make_prop(2, 13, PropMarkerKind::ExitCar, palette::kSunsetOrange),
        make_prop(6, 10, PropMarkerKind::NeonSign, palette::kSunsetOrange),
        make_prop(6, 16, PropMarkerKind::NeonSign, palette::kNeonCyan),
        make_prop(4, 3, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(4, 23, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(16, 7, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(25, 7, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(16, 19, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(25, 19, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(35, 12, PropMarkerKind::ClubTable, palette::kNeonPink),
        make_prop(35, 15, PropMarkerKind::ClubTable, palette::kNeonCyan),
        make_prop(11, 20, PropMarkerKind::CrateProp, palette::kSunsetOrange),
        make_prop(36, 3, PropMarkerKind::CrateProp, palette::kSunsetOrange),
        make_prop(36, 21, PropMarkerKind::CrateProp, palette::kSunsetOrange),
    };

    return level;
}

// =============================================================================
// Level 3 (Stage 4 — BOSS): Penthouse Zero Rooftop Helipad (32 x 26)
// =============================================================================
[[nodiscard]] LevelGrid build_level_3() {
    constexpr std::array<std::string_view, 26> kLayout = {{
        "NNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNN",  // 00
        "#ssssssssssssssssssssssssssssss#",  // 01
        "#ssHHHHHHHHHHHHHHHHHHHHHHHHHHss#",  // 02
        "#ssHssssssssssLLLLssssssssssHss#",  // 03
        "#ssHssssssssssssssssssssssssHss#",  // 04
        "#ssHsssNNssssssssssssssNNsssHss#",  // 05
        "#ssHsssNNssss::::::ssssNNsssHss#",  // 06
        "#ssHsssssssss:HHHH:sssssssssHss#",  // 07
        "#ssLsssssssss:H::H:sssssssssLss#",  // 08
        "#ssLsssssssss:H::H:sssssssssLss#",  // 09
        "#ssLsssssssss:HHHH:sssssssssLss#",  // 10
        "#ssHsssssssss::::::sssssssssHss#",  // 11
        "#ssHsssNNssssssssssssssNNsssHss#",  // 12
        "#ssHsssNNssssssssssssssNNsssHss#",  // 13
        "#ssHssssssssssssssssssssssssHss#",  // 14
        "#ssHssssssssssLLLLssssssssssHss#",  // 15
        "#ssHHHHHHHHHHHHHHHHHHHHHHHHHHss#",  // 16
        "#ssssssssssssssssssssssssssssss#",  // 17
        "#NNN=NNNNN=NNGGGGGGNN=NNNNN=NNN#",  // 18
        "#,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,#",  // 19
        "#,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,#",  // 20
        "#,,,,,,,,,,,,,,,,,,,,,,,,,EEEE,#",  // 21
        "#,,P,,,,,,,,,,,,,,,,,,,,,,EEEE,#",  // 22
        "#,,,,,,,,,,,,,,,,,,,,,,,,,EEEE,#",  // 23
        "#,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,#",  // 24
        "NNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNN",  // 25
    }};

    LevelGrid level{};
    level.metadata = kLevelMetadata[3];
    parse_ascii_grid(level, kLayout);

    level.player_spawn = level.tile_center(15, 22);
    level.player_facing_rad = -wope::kPi * 0.5F;
    level.player_starting_weapon = WeaponType::Pistol;
    level.player_starting_grenades = 3;

    // El Comandante (Rocket Launcher Boss) + 2 initial rooftop bodyguards.
    level.enemies = {
        make_enemy(16, 8, EnemyArchetype::RocketBoss, wope::kPi * 0.5F, true, 16, 11),
        make_enemy(11, 13, EnemyArchetype::PistolMobster, wope::kPi * 0.5F, true, 11, 10),
        make_enemy(20, 13, EnemyArchetype::BatThug, wope::kPi * 0.5F, true, 20, 10),
    };

    // Generous perimeter arsenal so the 3-phase boss battle never runs dry of ammo/explosives.
    level.pickups = {
        // Rooftop entry deck stash
        make_weapon_pickup(12, 21, WeaponType::Shotgun),
        make_weapon_pickup(19, 21, WeaponType::Bat),
        make_grenade_pickup(15, 20, 2),
        // West helipad perimeter
        make_weapon_pickup(2, 13, WeaponType::Shotgun),
        make_weapon_pickup(2, 5, WeaponType::Pistol),
        make_grenade_pickup(4, 15, 2),
        // East helipad perimeter
        make_weapon_pickup(29, 13, WeaponType::Shotgun),
        make_weapon_pickup(29, 5, WeaponType::Pistol),
        make_grenade_pickup(27, 15, 2),
        // North helipad perimeter
        make_weapon_pickup(11, 1, WeaponType::Pistol),
        make_weapon_pickup(20, 1, WeaponType::Shotgun),
        make_grenade_pickup(16, 1, 2),
    };

    // Rooftop penthouse helipad props.
    level.props = {
        make_prop(3, 22, PropMarkerKind::Phone, palette::kAcidYellow),
        make_prop(27, 22, PropMarkerKind::ExitCar, palette::kDangerRed),
        make_prop(12, 18, PropMarkerKind::NeonSign, palette::kDangerRed),
        make_prop(19, 18, PropMarkerKind::NeonSign, palette::kAcidYellow),
        make_prop(6, 23, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(23, 23, PropMarkerKind::PalmTree, palette::kPalmTeal),
        make_prop(1, 1, PropMarkerKind::SpeakerStack, palette::kDangerRed),
        make_prop(30, 1, PropMarkerKind::SpeakerStack, palette::kDangerRed),
        make_prop(1, 17, PropMarkerKind::CrateProp, palette::kSunsetOrange),
        make_prop(30, 17, PropMarkerKind::CrateProp, palette::kSunsetOrange),
    };

    return level;
}

}  // namespace

// =============================================================================
// LevelGrid Tile & Coordinate Queries
// =============================================================================

bool LevelGrid::in_bounds(wope::i32 tx, wope::i32 ty) const noexcept {
    return tx >= 0 && ty >= 0 && static_cast<wope::u32>(tx) < width_tiles &&
           static_cast<wope::u32>(ty) < height_tiles;
}

TileType LevelGrid::tile_at(wope::i32 tx, wope::i32 ty) const noexcept {
    if (!in_bounds(tx, ty)) {
        return TileType::Void;
    }
    const wope::usize idx =
        static_cast<wope::usize>(ty) * static_cast<wope::usize>(width_tiles) +
        static_cast<wope::usize>(tx);
    return (idx < tiles.size()) ? tiles[idx] : TileType::Void;
}

void LevelGrid::set_tile(wope::i32 tx, wope::i32 ty, TileType type) noexcept {
    if (!in_bounds(tx, ty)) {
        return;
    }
    const wope::usize idx =
        static_cast<wope::usize>(ty) * static_cast<wope::usize>(width_tiles) +
        static_cast<wope::usize>(tx);
    if (idx < tiles.size()) {
        tiles[idx] = type;
    }
}

wope::Vec2 LevelGrid::tile_center(wope::i32 tx, wope::i32 ty) const noexcept {
    const wope::f32 ts = safe_tile_size(tile_size);
    return wope::Vec2{
        (static_cast<wope::f32>(tx) + 0.5F) * ts,
        (static_cast<wope::f32>(ty) + 0.5F) * ts,
    };
}

wope::i32 LevelGrid::world_to_tile_x(wope::f32 wx) const noexcept {
    if (!std::isfinite(wx)) {
        return -1;
    }
    return static_cast<wope::i32>(std::floor(wx / safe_tile_size(tile_size)));
}

wope::i32 LevelGrid::world_to_tile_y(wope::f32 wy) const noexcept {
    if (!std::isfinite(wy)) {
        return -1;
    }
    return static_cast<wope::i32>(std::floor(wy / safe_tile_size(tile_size)));
}

wope::f32 LevelGrid::world_width() const noexcept {
    return static_cast<wope::f32>(width_tiles) * safe_tile_size(tile_size);
}

wope::f32 LevelGrid::world_height() const noexcept {
    return static_cast<wope::f32>(height_tiles) * safe_tile_size(tile_size);
}

bool LevelGrid::is_tile_solid_for_movement(wope::i32 tx, wope::i32 ty) const noexcept {
    switch (tile_at(tx, ty)) {
        case TileType::Asphalt:
        case TileType::Sidewalk:
        case TileType::FloorNeonTile:
        case TileType::FloorCarpet:
        case TileType::FloorWood:
        case TileType::FloorConcrete:
        case TileType::GlassShattered:
        case TileType::DoorFrame:
        case TileType::PhoneBooth:
        case TileType::ExitZone:
        case TileType::HazardStripe:
            return false;
        case TileType::Void:
        case TileType::WallOuter:
        case TileType::WallInterior:
        case TileType::WallNeonTrim:
        case TileType::GlassWindow:
        case TileType::LowCover:
        default:
            return true;
    }
}

bool LevelGrid::is_tile_solid_for_bullets(wope::i32 tx, wope::i32 ty) const noexcept {
    switch (tile_at(tx, ty)) {
        case TileType::Void:
        case TileType::WallOuter:
        case TileType::WallInterior:
        case TileType::WallNeonTrim:
        case TileType::GlassWindow:
            return true;
        case TileType::Asphalt:
        case TileType::Sidewalk:
        case TileType::FloorNeonTile:
        case TileType::FloorCarpet:
        case TileType::FloorWood:
        case TileType::FloorConcrete:
        case TileType::GlassShattered:
        case TileType::LowCover:
        case TileType::DoorFrame:
        case TileType::PhoneBooth:
        case TileType::ExitZone:
        case TileType::HazardStripe:
            return false;
        default:
            return true;
    }
}

bool LevelGrid::is_tile_blocking_vision(wope::i32 tx, wope::i32 ty) const noexcept {
    switch (tile_at(tx, ty)) {
        case TileType::Void:
        case TileType::WallOuter:
        case TileType::WallInterior:
        case TileType::WallNeonTrim:
            return true;
        case TileType::Asphalt:
        case TileType::Sidewalk:
        case TileType::FloorNeonTile:
        case TileType::FloorCarpet:
        case TileType::FloorWood:
        case TileType::FloorConcrete:
        case TileType::GlassWindow:
        case TileType::GlassShattered:
        case TileType::LowCover:
        case TileType::DoorFrame:
        case TileType::PhoneBooth:
        case TileType::ExitZone:
        case TileType::HazardStripe:
            return false;
        default:
            return true;
    }
}

bool LevelGrid::is_tile_breakable_glass(wope::i32 tx, wope::i32 ty) const noexcept {
    return tile_at(tx, ty) == TileType::GlassWindow;
}

bool LevelGrid::shatter_glass_at(wope::i32 tx, wope::i32 ty) noexcept {
    if (tile_at(tx, ty) != TileType::GlassWindow) {
        return false;
    }
    set_tile(tx, ty, TileType::GlassShattered);
    return true;
}

// =============================================================================
// Level Registry & Builder
// =============================================================================

wope::u32 level_count() noexcept {
    return kLevelCount;
}

const LevelMetadata& level_metadata(wope::u32 index) noexcept {
    return kLevelMetadata[index < kLevelCount ? index : 0U];
}

LevelGrid build_level(wope::u32 index) {
    switch (index) {
        case 0U:
            return build_level_0();
        case 1U:
            return build_level_1();
        case 2U:
            return build_level_2();
        case 3U:
            return build_level_3();
        default:
            return build_level_0();
    }
}

// =============================================================================
// Spatial Queries: DDA Raycast, Line of Sight, Circle-vs-Tilemap Resolution
// =============================================================================

LevelRaycastHit raycast_level(const LevelGrid& level, wope::Vec2 origin, wope::Vec2 dir,
                              wope::f32 max_distance, RaycastChannel channel) noexcept {
    LevelRaycastHit result{};
    result.point = origin;

    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(dir.x) ||
        !std::isfinite(dir.y) || !std::isfinite(max_distance) || max_distance <= 0.0F ||
        level.width_tiles == 0U || level.height_tiles == 0U || level.tiles.empty()) {
        result.distance = (std::isfinite(max_distance) && max_distance > 0.0F) ? max_distance : 0.0F;
        return result;
    }

    const wope::Vec2 unit_dir = wope::normalized(dir);
    if (wope::length_sq(unit_dir) <= 1.0e-8F) {
        return result;
    }

    const wope::f32 ts = safe_tile_size(level.tile_size);
    wope::i32 tx = static_cast<wope::i32>(std::floor(origin.x / ts));
    wope::i32 ty = static_cast<wope::i32>(std::floor(origin.y / ts));

    if (is_tile_blocking_for_channel(level, tx, ty, channel)) {
        result.hit = true;
        result.point = origin;
        result.normal = -unit_dir;
        result.distance = 0.0F;
        result.tile_x = tx;
        result.tile_y = ty;
        result.tile = level.tile_at(tx, ty);
        return result;
    }

    const wope::i32 step_x = (unit_dir.x > 0.0F) ? 1 : (unit_dir.x < 0.0F ? -1 : 0);
    const wope::i32 step_y = (unit_dir.y > 0.0F) ? 1 : (unit_dir.y < 0.0F ? -1 : 0);

    const wope::f32 inf = std::numeric_limits<wope::f32>::infinity();
    wope::f32 t_delta_x = inf;
    wope::f32 t_max_x = inf;
    if (step_x != 0) {
        t_delta_x = ts / std::abs(unit_dir.x);
        const wope::f32 next_boundary_x = static_cast<wope::f32>(step_x > 0 ? (tx + 1) : tx) * ts;
        t_max_x = std::max(0.0F, (next_boundary_x - origin.x) / unit_dir.x);
    }

    wope::f32 t_delta_y = inf;
    wope::f32 t_max_y = inf;
    if (step_y != 0) {
        t_delta_y = ts / std::abs(unit_dir.y);
        const wope::f32 next_boundary_y = static_cast<wope::f32>(step_y > 0 ? (ty + 1) : ty) * ts;
        t_max_y = std::max(0.0F, (next_boundary_y - origin.y) / unit_dir.y);
    }

    const wope::i32 max_steps =
        std::max(512, static_cast<wope::i32>(level.width_tiles + level.height_tiles) * 2 + 16);

    for (wope::i32 step = 0; step < max_steps; ++step) {
        wope::f32 dist = 0.0F;
        wope::Vec2 hit_normal{0.0F, 0.0F};

        if (t_max_x < t_max_y) {
            dist = t_max_x;
            if (dist > max_distance) {
                break;
            }
            t_max_x += t_delta_x;
            tx += step_x;
            hit_normal = wope::Vec2{static_cast<wope::f32>(-step_x), 0.0F};
        } else {
            dist = t_max_y;
            if (dist > max_distance) {
                break;
            }
            t_max_y += t_delta_y;
            ty += step_y;
            hit_normal = wope::Vec2{0.0F, static_cast<wope::f32>(-step_y)};
        }

        if (is_tile_blocking_for_channel(level, tx, ty, channel)) {
            result.hit = true;
            result.distance = dist;
            result.point = origin + unit_dir * dist;
            result.normal = hit_normal;
            result.tile_x = tx;
            result.tile_y = ty;
            result.tile = level.tile_at(tx, ty);
            return result;
        }
    }

    result.distance = max_distance;
    result.point = origin + unit_dir * max_distance;
    return result;
}

bool has_line_of_sight(const LevelGrid& level, wope::Vec2 from, wope::Vec2 to) noexcept {
    if (!std::isfinite(from.x) || !std::isfinite(from.y) || !std::isfinite(to.x) ||
        !std::isfinite(to.y)) {
        return false;
    }

    const wope::Vec2 delta = to - from;
    const wope::f32 dist = wope::length(delta);
    if (dist <= 1.0e-3F) {
        return !level.is_tile_blocking_vision(level.world_to_tile_x(from.x),
                                              level.world_to_tile_y(from.y));
    }

    const LevelRaycastHit hit = raycast_level(level, from, delta, dist, RaycastChannel::Vision);
    return !hit.hit;
}

wope::Vec2 resolve_circle_against_level(const LevelGrid& level, wope::Vec2 center, wope::f32 radius,
                                        bool* hit_wall, wope::Vec2* hit_normal) noexcept {
    if (hit_wall != nullptr) {
        *hit_wall = false;
    }
    if (hit_normal != nullptr) {
        *hit_normal = wope::Vec2{0.0F, 0.0F};
    }

    if (level.width_tiles == 0U || level.height_tiles == 0U || level.tiles.empty() ||
        !std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(radius)) {
        return center;
    }

    const wope::f32 r = std::max(0.0F, radius);
    const wope::f32 ts = safe_tile_size(level.tile_size);
    const wope::f32 map_w = static_cast<wope::f32>(level.width_tiles) * ts;
    const wope::f32 map_h = static_cast<wope::f32>(level.height_tiles) * ts;
    if (!std::isfinite(map_w) || !std::isfinite(map_h)) {
        return center;
    }

    wope::Vec2 pos = center;
    bool any_hit = false;
    wope::Vec2 accum_normal{0.0F, 0.0F};

    const wope::f32 clamp_min_x = std::min(r, map_w * 0.5F);
    const wope::f32 clamp_max_x = std::max(clamp_min_x, map_w - r);
    const wope::f32 clamp_min_y = std::min(r, map_h * 0.5F);
    const wope::f32 clamp_max_y = std::max(clamp_min_y, map_h - r);

    auto clamp_to_bounds = [&]() {
        if (pos.x < clamp_min_x) {
            pos.x = clamp_min_x;
            any_hit = true;
            accum_normal.x += 1.0F;
        } else if (pos.x > clamp_max_x) {
            pos.x = clamp_max_x;
            any_hit = true;
            accum_normal.x -= 1.0F;
        }
        if (pos.y < clamp_min_y) {
            pos.y = clamp_min_y;
            any_hit = true;
            accum_normal.y += 1.0F;
        } else if (pos.y > clamp_max_y) {
            pos.y = clamp_max_y;
            any_hit = true;
            accum_normal.y -= 1.0F;
        }
    };

    clamp_to_bounds();

    if (r > 0.0F) {
        const wope::f32 max_tx_f = static_cast<wope::f32>(level.width_tiles - 1U);
        const wope::f32 max_ty_f = static_cast<wope::f32>(level.height_tiles - 1U);

        // Three relaxation passes cleanly resolve concave corners and narrow doorways.
        for (wope::i32 pass = 0; pass < 3; ++pass) {
            const wope::f32 min_x_tile = std::floor((pos.x - r) / ts);
            const wope::f32 max_x_tile = std::floor((pos.x + r) / ts);
            const wope::f32 min_y_tile = std::floor((pos.y - r) / ts);
            const wope::f32 max_y_tile = std::floor((pos.y + r) / ts);
            if (max_x_tile < 0.0F || min_x_tile > max_tx_f || max_y_tile < 0.0F ||
                min_y_tile > max_ty_f) {
                break;
            }

            const wope::i32 min_tx = static_cast<wope::i32>(std::clamp(min_x_tile, 0.0F, max_tx_f));
            const wope::i32 max_tx = static_cast<wope::i32>(std::clamp(max_x_tile, 0.0F, max_tx_f));
            const wope::i32 min_ty = static_cast<wope::i32>(std::clamp(min_y_tile, 0.0F, max_ty_f));
            const wope::i32 max_ty = static_cast<wope::i32>(std::clamp(max_y_tile, 0.0F, max_ty_f));

            bool resolved_any = false;
            for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
                for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
                    if (!level.is_tile_solid_for_movement(tx, ty)) {
                        continue;
                    }

                    const wope::f32 rx0 = static_cast<wope::f32>(tx) * ts;
                    const wope::f32 ry0 = static_cast<wope::f32>(ty) * ts;
                    const wope::f32 rx1 = rx0 + ts;
                    const wope::f32 ry1 = ry0 + ts;

                    const wope::f32 closest_x = std::clamp(pos.x, rx0, rx1);
                    const wope::f32 closest_y = std::clamp(pos.y, ry0, ry1);
                    const wope::f32 dx = pos.x - closest_x;
                    const wope::f32 dy = pos.y - closest_y;
                    const wope::f32 dist_sq = dx * dx + dy * dy;

                    if (dist_sq < r * r) {
                        resolved_any = true;
                        any_hit = true;
                        if (dist_sq > 1.0e-6F) {
                            const wope::f32 dist = std::sqrt(dist_sq);
                            const wope::f32 nx = dx / dist;
                            const wope::f32 ny = dy / dist;
                            const wope::f32 push = r - dist;
                            pos.x += nx * push;
                            pos.y += ny * push;
                            accum_normal.x += nx;
                            accum_normal.y += ny;
                        } else {
                            struct EscapeCandidate {
                                wope::Vec2 escaped_pos;
                                wope::Vec2 normal;
                                wope::f32 overlap;
                                wope::i32 tier;
                            };

                            auto make_candidate = [&](wope::Vec2 escaped_pos, wope::Vec2 normal,
                                                      wope::f32 overlap, wope::i32 ntx,
                                                      wope::i32 nty) -> EscapeCandidate {
                                const bool in_clamp =
                                    escaped_pos.x >= clamp_min_x && escaped_pos.x <= clamp_max_x &&
                                    escaped_pos.y >= clamp_min_y && escaped_pos.y <= clamp_max_y;
                                const bool neighbor_open =
                                    level.in_bounds(ntx, nty) &&
                                    !level.is_tile_solid_for_movement(ntx, nty);
                                const wope::i32 tier = in_clamp ? (neighbor_open ? 0 : 1) : 2;
                                return EscapeCandidate{escaped_pos, normal, overlap, tier};
                            };

                            const std::array<EscapeCandidate, 4> candidates = {{
                                make_candidate({rx0 - r, pos.y}, {-1.0F, 0.0F}, pos.x - rx0, tx - 1,
                                               ty),
                                make_candidate({rx1 + r, pos.y}, {1.0F, 0.0F}, rx1 - pos.x, tx + 1,
                                               ty),
                                make_candidate({pos.x, ry0 - r}, {0.0F, -1.0F}, pos.y - ry0, tx,
                                               ty - 1),
                                make_candidate({pos.x, ry1 + r}, {0.0F, 1.0F}, ry1 - pos.y, tx,
                                               ty + 1),
                            }};

                            const EscapeCandidate* best = &candidates[0];
                            for (wope::usize ci = 1U; ci < candidates.size(); ++ci) {
                                if (candidates[ci].tier < best->tier ||
                                    (candidates[ci].tier == best->tier &&
                                     candidates[ci].overlap < best->overlap)) {
                                    best = &candidates[ci];
                                }
                            }
                            pos = best->escaped_pos;
                            accum_normal += best->normal;
                        }
                    }
                }
            }

            if (!resolved_any) {
                break;
            }
        }
    }

    clamp_to_bounds();

    if (any_hit) {
        if (hit_wall != nullptr) {
            *hit_wall = true;
        }
        if (hit_normal != nullptr) {
            *hit_normal = wope::normalized_or(accum_normal, wope::Vec2{1.0F, 0.0F});
        }
    }

    return pos;
}

}  // namespace florida_phone_call
