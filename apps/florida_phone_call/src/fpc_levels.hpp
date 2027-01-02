#pragma once

/**
 * @file fpc_levels.hpp
 * @brief Level layouts, spawn specifications, tile collision/vision queries, and DDA raycasts for
 *        all 4 levels of Florida Phone Call (3 action levels + 4th rocket-boss arena).
 */

#include <vector>

#include "fpc_types.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"

namespace florida_phone_call {

enum class PropMarkerKind : wope::u8 {
    Phone = 0,
    ExitCar = 1,
    NeonSign = 2,
    PalmTree = 3,
    ClubTable = 4,
    SpeakerStack = 5,
    CrateProp = 6,
};

struct EnemySpawnSpec {
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    EnemyArchetype archetype{EnemyArchetype::BatThug};
    WeaponType weapon{WeaponType::Bat};
    wope::f32 facing_angle_rad{0.0F};
    wope::i32 patrol_tile_x{0};
    wope::i32 patrol_tile_y{0};
    bool has_patrol{false};
};

struct PickupSpawnSpec {
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    WeaponType weapon{WeaponType::Pistol};
    wope::i32 ammo_override{-1};  // <= 0 uses WeaponSpec::max_ammo
    bool is_grenade_pack{false};
    wope::i32 grenade_count{1};
};

struct DoorSpawnSpec {
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    bool horizontal{true};
    bool locked{false};
};

struct PropMarkerSpec {
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    PropMarkerKind kind{PropMarkerKind::PalmTree};
    wope::Color accent{palette::kNeonPink};
};

struct LevelGrid {
    wope::u32 width_tiles{0U};
    wope::u32 height_tiles{0U};
    wope::u32 tile_size{kTileSize};
    std::vector<TileType> tiles{};
    LevelMetadata metadata{};

    wope::Vec2 player_spawn{48.0F, 48.0F};
    wope::f32 player_facing_rad{0.0F};
    WeaponType player_starting_weapon{WeaponType::Bat};
    wope::i32 player_starting_grenades{2};

    wope::Vec2 phone_pos{32.0F, 32.0F};
    wope::Vec2 exit_car_pos{48.0F, 48.0F};
    wope::RectF exit_zone_rect{24.0F, 24.0F, 48.0F, 48.0F};

    std::vector<EnemySpawnSpec> enemies{};
    std::vector<PickupSpawnSpec> pickups{};
    std::vector<DoorSpawnSpec> doors{};
    std::vector<PropMarkerSpec> props{};

    [[nodiscard]] bool in_bounds(wope::i32 tx, wope::i32 ty) const noexcept;
    [[nodiscard]] TileType tile_at(wope::i32 tx, wope::i32 ty) const noexcept;
    void set_tile(wope::i32 tx, wope::i32 ty, TileType type) noexcept;

    [[nodiscard]] wope::Vec2 tile_center(wope::i32 tx, wope::i32 ty) const noexcept;
    [[nodiscard]] wope::i32 world_to_tile_x(wope::f32 wx) const noexcept;
    [[nodiscard]] wope::i32 world_to_tile_y(wope::f32 wy) const noexcept;
    [[nodiscard]] wope::f32 world_width() const noexcept;
    [[nodiscard]] wope::f32 world_height() const noexcept;

    /// Solid to walking actors (walls, void, intact glass, low cover).
    [[nodiscard]] bool is_tile_solid_for_movement(wope::i32 tx, wope::i32 ty) const noexcept;
    /// Blocks bullets/rockets (walls, void, intact glass; low cover can be shot over).
    [[nodiscard]] bool is_tile_solid_for_bullets(wope::i32 tx, wope::i32 ty) const noexcept;
    /// Blocks AI line-of-sight (walls, void; glass and low cover are see-through).
    [[nodiscard]] bool is_tile_blocking_vision(wope::i32 tx, wope::i32 ty) const noexcept;
    /// Returns true if the tile is an intact breakable glass window.
    [[nodiscard]] bool is_tile_breakable_glass(wope::i32 tx, wope::i32 ty) const noexcept;
    /// Converts GlassWindow -> GlassShattered and returns true if shattered.
    bool shatter_glass_at(wope::i32 tx, wope::i32 ty) noexcept;
};

enum class RaycastChannel : wope::u8 {
    Vision = 0,
    Bullet = 1,
    Movement = 2,
};

struct LevelRaycastHit {
    bool hit{false};
    wope::Vec2 point{0.0F, 0.0F};
    wope::Vec2 normal{0.0F, 0.0F};
    wope::f32 distance{0.0F};
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    TileType tile{TileType::Void};
};

[[nodiscard]] wope::u32 level_count() noexcept;
[[nodiscard]] const LevelMetadata& level_metadata(wope::u32 index) noexcept;

/// Builds level 0 (Neon Motel), 1 (Palm Club), 2 (Biscayne Docks), or 3 (Penthouse Zero Boss).
[[nodiscard]] LevelGrid build_level(wope::u32 index);

/// Grid-DDA raycast against the level tiles using the requested collision channel.
[[nodiscard]] LevelRaycastHit raycast_level(const LevelGrid& level, wope::Vec2 origin,
                                            wope::Vec2 dir, wope::f32 max_distance,
                                            RaycastChannel channel) noexcept;

/// Returns true if `from` has unobstructed visual line-of-sight to `to`.
[[nodiscard]] bool has_line_of_sight(const LevelGrid& level, wope::Vec2 from,
                                     wope::Vec2 to) noexcept;

/// Resolves a circular actor against movement-blocking tiles, sliding smoothly along walls.
[[nodiscard]] wope::Vec2 resolve_circle_against_level(const LevelGrid& level, wope::Vec2 center,
                                                      wope::f32 radius, bool* hit_wall = nullptr,
                                                      wope::Vec2* hit_normal = nullptr) noexcept;

}  // namespace florida_phone_call
