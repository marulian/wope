#pragma once

#include <array>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace tank_u_3d {

// Native crisp pixel-art 4:3 screen layout (scales cleanly to 1280x960 at 2x).
inline constexpr wope::u32 kScreenWidth = 640U;
inline constexpr wope::u32 kScreenHeight = 480U;
inline constexpr wope::u32 kWindowScale = 2U;

// 3D perspective viewport rect inside the 640x480 composite screen.
inline constexpr wope::u32 kViewportX = 10U;
inline constexpr wope::u32 kViewportY = 20U;
inline constexpr wope::u32 kViewportWidth = 512U;
inline constexpr wope::u32 kViewportHeight = 432U;

// Authentic Tank U 26x26 sub-tile simulation space (8x8 units per sub-tile = 208x208).
inline constexpr wope::u32 kSubTileSize = 8U;
inline constexpr wope::u32 kGridSize = 26U;
inline constexpr wope::u32 kPlayfieldSize = kSubTileSize * kGridSize;  // 208x208

inline constexpr wope::u32 kTankSize = 16U;
inline constexpr wope::u32 kBulletSize = 4U;
inline constexpr wope::u32 kExplosionSize = 24U;
inline constexpr wope::u32 kStageCount = 4U;
inline constexpr wope::u32 kMaxPlayers = 4U;

inline constexpr wope::u16 kInputBtnFire = 1U << 0U;

enum class Direction : wope::u8 {
    Up = 0,
    Down = 1,
    Left = 2,
    Right = 3,
};

enum class TileType : wope::u16 {
    Empty = 0,
    Brick = 1,
    Steel = 2,
    Water = 3,
    Ice = 4,
    EagleBase = 5,
    Count = 6,
};

enum class PropKind : wope::u8 {
    ExplosiveBarrel = 0,
    SupplyCrate = 1,
    SandbagBarricade = 2,
    WatchTower = 3,
    Count = 4,
};

enum class TankKind : wope::u8 {
    Player = 0,
    Basic = 1,
    Fast = 2,
    Power = 3,
    Armor = 4,
};

enum class PowerUpKind : wope::u8 {
    Star = 0,
    Helmet = 1,
    Shovel = 2,
    Clock = 3,
    Grenade = 4,
    ExtraLife = 5,
    Count = 6,
};

enum class GamePhase : wope::u8 {
    StageIntro = 0,
    Playing = 1,
    Paused = 2,
    StageClear = 3,
    GameOver = 4,
    Victory = 5,
    MultiplayerLobby = 6,
};

enum class CameraPreset : wope::u8 {
    Tactical3D = 0,   // Default top-down perspective (~62 deg pitch), full arena clearly framed.
    ClassicHigh = 1,  // Steep arcade perspective (~74 deg pitch) with crisp 3D elevation.
    ActionTilt = 2,   // Dramatic angled 3D perspective (~48 deg pitch) with subtle player tracking.
    Count = 3,
};

enum class SimEventKind : wope::u8 {
    TankFired = 0,
    BrickDestroyed = 1,
    SteelHit = 2,
    SteelDestroyed = 3,
    TankHit = 4,
    TankDestroyed = 5,
    EagleDestroyed = 6,
    PowerUpSpawned = 7,
    PowerUpCollected = 8,
    StageStart = 9,
    StageClear = 10,
    GameOver = 11,
    Victory = 12,
    PropHit = 13,
    PropDestroyed = 14,
    BarrelExplosion = 15,
    GiantFootstep = 16,
    GiantHit = 17,
    GiantStomp = 18,
    GiantDestroyed = 19,
};

struct SimEvent {
    SimEventKind kind{SimEventKind::TankFired};
    wope::Vec2 sim_pos{0.0F, 0.0F};
    Direction dir{Direction::Up};
    wope::u32 tank_sim_id{0U};
    wope::u32 value{0U};
    bool is_player{false};
    wope::Vec2 hit_dir{0.0F, 0.0F};
};

// Palette constants shared between 3D assets and 2D HUD.
inline constexpr wope::Color kColBlack{8U, 10U, 14U, 255U};
inline constexpr wope::Color kColFrameBg{32U, 36U, 44U, 255U};
inline constexpr wope::Color kColFrameBorder{78U, 86U, 100U, 255U};
inline constexpr wope::Color kColWhite{248U, 248U, 252U, 255U};
inline constexpr wope::Color kColGold{238U, 174U, 46U, 255U};
inline constexpr wope::Color kColGoldLight{255U, 228U, 152U, 255U};
inline constexpr wope::Color kColGoldDark{168U, 104U, 18U, 255U};
inline constexpr wope::Color kColSilver{212U, 218U, 226U, 255U};
inline constexpr wope::Color kColSilverDark{126U, 134U, 148U, 255U};
inline constexpr wope::Color kColRed{226U, 58U, 42U, 255U};
inline constexpr wope::Color kColRedDark{144U, 28U, 22U, 255U};
inline constexpr wope::Color kColOrange{252U, 152U, 56U, 255U};
inline constexpr wope::Color kColCyan{66U, 198U, 252U, 255U};
inline constexpr wope::Color kColCyanDark{16U, 118U, 214U, 255U};
inline constexpr wope::Color kColGreen{88U, 218U, 94U, 255U};
inline constexpr wope::Color kColGreenDark{24U, 144U, 42U, 255U};
inline constexpr wope::Color kColCoral{228U, 88U, 174U, 255U};

[[nodiscard]] constexpr wope::Color player_accent_color(wope::u32 player_index) noexcept {
    switch (player_index % kMaxPlayers) {
        case 0U:
            return kColGold;
        case 1U:
            return kColGreen;
        case 2U:
            return kColCyan;
        case 3U:
            return kColCoral;
        default:
            return kColGold;
    }
}

[[nodiscard]] constexpr const char* camera_preset_name(CameraPreset preset) noexcept {
    switch (preset) {
        case CameraPreset::Tactical3D:
            return "TACTICAL";
        case CameraPreset::ClassicHigh:
            return "HIGH TOP";
        case CameraPreset::ActionTilt:
            return "ACTION";
        default:
            return "TACTICAL";
    }
}

[[nodiscard]] constexpr wope::f32 sim_to_world(wope::f32 sim_coord) noexcept {
    return sim_coord * (1.0F / static_cast<wope::f32>(kSubTileSize));
}

[[nodiscard]] constexpr wope::Vec3 sim_to_world_pos(wope::f32 sim_x, wope::f32 sim_y,
                                                    wope::f32 world_y = 0.0F) noexcept {
    return wope::Vec3{sim_to_world(sim_x), world_y, sim_to_world(sim_y)};
}

/// Yaw in radians around +Y where local mesh forward is -Z (North / Direction::Up).
[[nodiscard]] constexpr wope::f32 direction_to_yaw(Direction dir) noexcept {
    switch (dir) {
        case Direction::Up:
            return 0.0F;
        case Direction::Right:
            return -wope::kPi * 0.5F;
        case Direction::Down:
            return wope::kPi;
        case Direction::Left:
            return wope::kPi * 0.5F;
    }
    return 0.0F;
}

[[nodiscard]] constexpr wope::u64 encode_match_seed(wope::u32 stage_index,
                                                    wope::u64 rng_seed) noexcept {
    const wope::u64 sid = static_cast<wope::u64>(stage_index % kStageCount);
    return (rng_seed & ~0xFFULL) | sid;
}

[[nodiscard]] constexpr wope::u32 decode_match_stage(wope::u64 match_seed) noexcept {
    const wope::u64 raw = match_seed & 0xFFULL;
    if (raw >= static_cast<wope::u64>(kStageCount)) {
        return 0U;
    }
    return static_cast<wope::u32>(raw);
}

[[nodiscard]] constexpr wope::Vec2 player_spawn_pos(wope::u32 player_index) noexcept {
    constexpr std::array<wope::Vec2, kMaxPlayers> kPads = {{
        {64.0F, 192.0F},
        {128.0F, 192.0F},
        {32.0F, 192.0F},
        {160.0F, 192.0F},
    }};
    return kPads[player_index % kMaxPlayers];
}

[[nodiscard]] constexpr wope::Vec2 direction_to_vec(Direction dir) noexcept {
    switch (dir) {
        case Direction::Up:
            return wope::Vec2{0.0F, -1.0F};
        case Direction::Down:
            return wope::Vec2{0.0F, 1.0F};
        case Direction::Left:
            return wope::Vec2{-1.0F, 0.0F};
        case Direction::Right:
            return wope::Vec2{1.0F, 0.0F};
    }
    return wope::Vec2{0.0F, -1.0F};
}

[[nodiscard]] constexpr Direction opposite_direction(Direction dir) noexcept {
    switch (dir) {
        case Direction::Up:
            return Direction::Down;
        case Direction::Down:
            return Direction::Up;
        case Direction::Left:
            return Direction::Right;
        case Direction::Right:
            return Direction::Left;
    }
    return Direction::Down;
}

}  // namespace tank_u_3d
