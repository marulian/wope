#pragma once

#include <vector>

#include "tu3d_types.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/renderer3d.hpp"

namespace tank_u_3d {

struct StageTheme3D {
    wope::Atmosphere3D atmosphere{
        .sky_top = {18U, 24U, 36U, 255U},
        .sky_bottom = {42U, 48U, 64U, 255U},
        .light = {},
    };
    wope::Color ground_tint{182U, 186U, 196U, 255U};
    wope::Color border_tint{132U, 140U, 154U, 255U};
    wope::Color brick_tint{255U, 255U, 255U, 255U};
    wope::Color steel_tint{244U, 248U, 255U, 255U};
};

struct PropPlacement {
    PropKind kind{PropKind::SupplyCrate};
    wope::Vec2 sim_pos{0.0F, 0.0F};
};

struct StageDefinition {
    const char* name{};
    std::vector<wope::u16> tiles{};
    std::vector<wope::Vec2> forest_positions{};
    std::vector<PropPlacement> props{};
    std::vector<TankKind> enemy_wave{};
    StageTheme3D theme{};
    bool has_giant_enemy{false};
};

[[nodiscard]] StageDefinition load_stage(wope::u32 stage_index);
[[nodiscard]] StageTheme3D stage_theme(wope::u32 stage_index) noexcept;
[[nodiscard]] std::vector<wope::u8> build_tank_u_solid_flags();
void set_eagle_fortress_tiles(wope::components::TilemapComponent& map, TileType wall_tile);

}  // namespace tank_u_3d
