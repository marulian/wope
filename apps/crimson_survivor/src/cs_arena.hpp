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

struct DestructiblePropSlot {
    wope::Vec2 pos{0.0F, 0.0F};
    DestructiblePropKind kind{DestructiblePropKind::WoodenCrate};
};

struct ArenaLayout {
    wope::u32 width{kArenaTilesW};
    wope::u32 height{kArenaTilesH};
    std::vector<wope::u16> tiles{};
    std::vector<wope::u8> solid_flags{};
    wope::Vec2 player_spawn{kArenaWidthF * 0.5F, kArenaHeightF * 0.5F};
    std::vector<wope::Vec2> torch_slots{};
    std::vector<DestructiblePropSlot> prop_slots{};
};

[[nodiscard]] std::vector<wope::u8> build_arena_solid_flags();
[[nodiscard]] ArenaLayout build_gothic_arena();

}  // namespace crimson_survivor
