#pragma once

/**
 * @file cs_arena.hpp
 * @brief Deterministic gothic graveyard arena generator and solid tile collision helpers.
 */

#include <vector>

#include "cs_types.hpp"
#include "wope/core/types.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/math/math.hpp"

namespace crimson_survivor {

struct ArenaLayout {
    wope::u32 width{kArenaTilesW};
    wope::u32 height{kArenaTilesH};
    std::vector<wope::u16> tiles{};
    std::vector<wope::u8> solid_flags{};
    wope::Vec2 player_spawn{kArenaWidthF * 0.5F, kArenaHeightF * 0.5F};
    std::vector<wope::Vec2> torch_slots{};
};

[[nodiscard]] std::vector<wope::u8> build_arena_solid_flags();
[[nodiscard]] ArenaLayout build_gothic_arena();

/// Resolves a circular actor against solid tiles in `tilemap` and clamps inside arena bounds.
[[nodiscard]] wope::Vec2 resolve_circle_tile_collision(
    const wope::components::TilemapComponent& tilemap, wope::Vec2 center, wope::f32 radius) noexcept;

}  // namespace crimson_survivor
