#pragma once

#include <array>

#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace battle_city {

inline constexpr wope::u32 kScreenWidth = 256U;
inline constexpr wope::u32 kScreenHeight = 240U;
inline constexpr wope::u32 kWindowScale = 3U;

inline constexpr wope::u32 kPlayfieldOffsetX = 16U;
inline constexpr wope::u32 kPlayfieldOffsetY = 16U;
inline constexpr wope::u32 kSubTileSize = 8U;
inline constexpr wope::u32 kGridSize = 26U;
inline constexpr wope::u32 kPlayfieldSize = kSubTileSize * kGridSize;  // 208x208

inline constexpr wope::u32 kTankSize = 16U;
inline constexpr wope::u32 kBulletSize = 4U;
inline constexpr wope::u32 kExplosionSize = 24U;
inline constexpr wope::u32 kStageCount = 3U;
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

}  // namespace battle_city
