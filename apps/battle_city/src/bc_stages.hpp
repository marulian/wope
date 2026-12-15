#pragma once

#include <vector>

#include "bc_types.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/math/math.hpp"

namespace battle_city {

struct StageDefinition {
    const char* name{};
    std::vector<wope::u16> tiles{};
    std::vector<wope::Vec2> forest_positions{};
    std::vector<TankKind> enemy_wave{};
};

[[nodiscard]] StageDefinition load_stage(wope::u32 stage_index);
[[nodiscard]] std::vector<wope::u8> build_battle_city_solid_flags();
void set_eagle_fortress_tiles(wope::components::TilemapComponent& map, TileType wall_tile);

}  // namespace battle_city
