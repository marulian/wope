#pragma once

#include <vector>

#include "tu_types.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/math/math.hpp"

namespace tank_u {

struct StageDefinition {
    const char* name{};
    std::vector<wope::u16> tiles{};
    std::vector<wope::Vec2> forest_positions{};
    std::vector<TankKind> enemy_wave{};
};

[[nodiscard]] StageDefinition load_stage(wope::u32 stage_index);
[[nodiscard]] std::vector<wope::u8> build_tank_u_solid_flags();
void set_eagle_fortress_tiles(wope::components::TilemapComponent& map, TileType wall_tile);

}  // namespace tank_u
