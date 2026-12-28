#pragma once

#include <array>
#include <vector>

#include "tu3d_types.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/renderer/pixel_buffer.hpp"
#include "wope/renderer/renderer3d.hpp"

namespace tank_u_3d {

inline constexpr wope::u32 kHudIconCols = 3U;
inline constexpr wope::u32 kHudIconWidth = 8U * kHudIconCols;
inline constexpr wope::u32 kHudIconHeight = 8U;

struct TankPalette3D {
    wope::Color highlight{};
    wope::Color primary{};
    wope::Color shadow{};
    wope::Color trim{};
};

/// Multi-part 3D tank mesh split so treads animate and barrels recoil independently.
struct TankMeshParts {
    wope::Mesh3D treads{};
    wope::Mesh3D hull{};
    wope::Mesh3D turret{};
    wope::Mesh3D barrel{};
};

/// Articulated towering Giant Colossus 3D mesh parts (all limbs pivoted at joint origin).
struct GiantMeshParts {
    wope::Mesh3D pelvis{};
    wope::Mesh3D torso{};
    wope::Mesh3D head{};
    wope::Mesh3D visor{};
    wope::Mesh3D shoulder_l{};
    wope::Mesh3D shoulder_r{};
    wope::Mesh3D upper_arm{};
    wope::Mesh3D forearm{};
    wope::Mesh3D thigh{};
    wope::Mesh3D shin_foot{};
};

/// Neighbor-culled static/dynamic 3D meshes for a 26x26 battlefield stage.
struct TerrainMeshSet {
    wope::Mesh3D floor{};
    wope::Mesh3D spawn_pads{};
    wope::Mesh3D perimeter{};
    wope::Mesh3D bricks{};
    wope::Mesh3D steel{};
    wope::Mesh3D water_banks{};
    wope::Mesh3D water_surface{};
    wope::Mesh3D ice{};
};

/// Procedural 3D textures and meshes shared across Tank U 3D rendering.
struct Assets3D {
    // Procedural pixel-art 3D surface textures (self-contained owning wope::Texture3D buffers).
    wope::Texture3D brick_tex{};
    wope::Texture3D steel_tex{};
    std::array<wope::Texture3D, 3> water_tex{};
    wope::Texture3D ice_tex{};
    wope::Texture3D ground_tex{};
    wope::Texture3D bank_tex{};
    wope::Texture3D forest_tex{};
    std::array<wope::Texture3D, 2> tread_tex{};

    // Multi-part 3D tank meshes:
    // Player tiers 0..3 + Basic, Fast, Power, Armor enemy silhouettes.
    std::array<TankMeshParts, 4> player_tanks{};
    TankMeshParts basic_enemy{};
    TankMeshParts fast_enemy{};
    TankMeshParts power_enemy{};
    TankMeshParts armor_enemy{};

    // Towering articulated Giant Enemy Colossus (Stage 4).
    GiantMeshParts giant_enemy{};

    // Destructible environment props (ExplosiveBarrel, SupplyCrate, SandbagBarricade, WatchTower).
    std::array<wope::Mesh3D, static_cast<wope::usize>(PropKind::Count)> prop_meshes{};
    wope::Mesh3D brick_collapse_mesh{};
    wope::Mesh3D muzzle_flash_mesh{};

    // Monument, foliage, projectiles, power-ups, and FX meshes.
    wope::Mesh3D eagle_alive{};
    wope::Mesh3D eagle_dead{};
    wope::Mesh3D tree_trunk{};
    wope::Mesh3D tree_canopy{};
    wope::Mesh3D bullet_shell{};
    wope::Mesh3D bullet_piercing{};
    wope::Mesh3D spawn_star{};
    wope::Mesh3D shield_dome{};
    wope::Mesh3D player_gem{};
    wope::Mesh3D explosion_core{};
    wope::Mesh3D explosion_outer{};
    wope::Mesh3D powerup_pedestal{};
    std::array<wope::Mesh3D, static_cast<wope::usize>(PowerUpKind::Count)> powerup_icons{};

    void build();
};

[[nodiscard]] TankPalette3D tank_palette_for(const struct TankComponent& tank) noexcept;
[[nodiscard]] TerrainMeshSet build_terrain_meshes(const wope::components::TilemapComponent& map);
[[nodiscard]] std::vector<wope::u8> build_hud_icons_rgba();

}  // namespace tank_u_3d
