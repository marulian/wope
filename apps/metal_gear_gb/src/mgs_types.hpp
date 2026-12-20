#pragma once

#include <cmath>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/math/math.hpp"

namespace metal_gear {

inline constexpr wope::u32 kScreenWidth = 160U;
inline constexpr wope::u32 kScreenHeight = 144U;
inline constexpr wope::u32 kPlayfieldHeight = 128U;
inline constexpr wope::u32 kHudHeight = kScreenHeight - kPlayfieldHeight;
inline constexpr wope::u32 kWindowScale = 5U;

inline constexpr wope::u32 kTileSize = 16U;
inline constexpr wope::u32 kMapCols = 24U;
inline constexpr wope::u32 kMapRows = 16U;

inline constexpr wope::u32 kWorldCanvasWidth = kScreenWidth + 2U;
inline constexpr wope::u32 kWorldCanvasHeight = kPlayfieldHeight + 2U;

inline constexpr wope::f32 kPi = 3.14159265F;

enum class FacingDirection : wope::u8 {
    Down = 0,
    Up = 1,
    Left = 2,
    Right = 3
};

enum class SnakePosture : wope::u8 {
    Standing = 0,
    Crawling = 1,
    WallPressed = 2,
    CardboardBox = 3,
    Attacking = 4
};

enum class AlertPhase : wope::u8 {
    Infiltration = 0,
    Alert = 1,
    Evasion = 2,
    Caution = 3
};

enum class EquippedWeapon : wope::u8 {
    Fist = 0,
    Socom = 1
};

enum class StageStatus : wope::u8 {
    Briefing = 0,
    Playing = 1,
    Paused = 2,
    StageClear = 3,
    GameOver = 4,
    MissionComplete = 5
};

enum class TileId : wope::u16 {
    Floor = 0,
    FloorAlt = 1,
    Wall = 2,
    WallTop = 3,
    LowCrate = 4,
    CrawlVent = 5,
    MetalGrate = 6,
    WaterPuddle = 7,
    LockedDoor = 8,
    OpenDoor = 9,
    Elevator = 10,
    HazardStripe = 11,
    VentRoof = 12,
    WallCap = 13,
    MetalGearDeck = 14,
    MetalGearHull = 15,
    Count = 16
};

enum class PickupKind : wope::u8 {
    Keycard = 0,
    Ration = 1,
    Socom = 2,
    CardboardBox = 3,
    Ammo = 4
};

enum class SfxId : wope::u8 {
    Alert = 0,
    Knock = 1,
    FootstepNoise = 2,
    Punch = 3,
    Takedown = 4,
    SocomShot = 5,
    EnemyShot = 6,
    Pickup = 7,
    DoorOpen = 8,
    Codec = 9,
    PlayerHurt = 10,
    Elevator = 11
};

[[nodiscard]] constexpr wope::Vec2 direction_to_vec(FacingDirection dir) noexcept {
    switch (dir) {
        case FacingDirection::Down:
            return wope::Vec2{0.0F, 1.0F};
        case FacingDirection::Up:
            return wope::Vec2{0.0F, -1.0F};
        case FacingDirection::Left:
            return wope::Vec2{-1.0F, 0.0F};
        case FacingDirection::Right:
            return wope::Vec2{1.0F, 0.0F};
    }
    return wope::Vec2{0.0F, 1.0F};
}

[[nodiscard]] constexpr FacingDirection opposite_direction(FacingDirection dir) noexcept {
    switch (dir) {
        case FacingDirection::Down:
            return FacingDirection::Up;
        case FacingDirection::Up:
            return FacingDirection::Down;
        case FacingDirection::Left:
            return FacingDirection::Right;
        case FacingDirection::Right:
            return FacingDirection::Left;
    }
    return FacingDirection::Down;
}

[[nodiscard]] constexpr wope::f32 direction_to_angle(FacingDirection dir) noexcept {
    switch (dir) {
        case FacingDirection::Right:
            return 0.0F;
        case FacingDirection::Down:
            return kPi * 0.5F;
        case FacingDirection::Left:
            return kPi;
        case FacingDirection::Up:
            return -kPi * 0.5F;
    }
    return kPi * 0.5F;
}

[[nodiscard]] inline FacingDirection vec_to_direction(wope::Vec2 v,
                                                      FacingDirection fallback) noexcept {
    if (std::abs(v.x) < 0.001F && std::abs(v.y) < 0.001F) {
        return fallback;
    }
    if (std::abs(v.x) >= std::abs(v.y)) {
        return v.x >= 0.0F ? FacingDirection::Right : FacingDirection::Left;
    }
    return v.y >= 0.0F ? FacingDirection::Down : FacingDirection::Up;
}

[[nodiscard]] inline std::vector<wope::u8> build_base_tile_flags() {
    using wope::tile_flag::kBlocksStanding;
    using wope::tile_flag::kBlocksVision;
    using wope::tile_flag::kLowCover;
    using wope::tile_flag::kNoisy;
    using wope::tile_flag::kSolid;

    std::vector<wope::u8> flags(static_cast<wope::usize>(TileId::Count), wope::tile_flag::kNone);
    flags[static_cast<wope::usize>(TileId::Wall)] = static_cast<wope::u8>(kSolid | kBlocksVision);
    flags[static_cast<wope::usize>(TileId::WallTop)] =
        static_cast<wope::u8>(kSolid | kBlocksVision);
    flags[static_cast<wope::usize>(TileId::MetalGearHull)] =
        static_cast<wope::u8>(kSolid | kBlocksVision);
    flags[static_cast<wope::usize>(TileId::LockedDoor)] =
        static_cast<wope::u8>(kSolid | kBlocksVision);
    flags[static_cast<wope::usize>(TileId::LowCrate)] = static_cast<wope::u8>(kSolid | kLowCover);
    flags[static_cast<wope::usize>(TileId::CrawlVent)] =
        static_cast<wope::u8>(kBlocksStanding | kBlocksVision);
    flags[static_cast<wope::usize>(TileId::MetalGrate)] = kNoisy;
    flags[static_cast<wope::usize>(TileId::WaterPuddle)] = kNoisy;
    return flags;
}

}  // namespace metal_gear
