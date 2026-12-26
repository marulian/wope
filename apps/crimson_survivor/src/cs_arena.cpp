#include "cs_arena.hpp"

#include <algorithm>
#include <cmath>

#include "wope/core/rng.hpp"

namespace crimson_survivor {

std::vector<wope::u8> build_arena_solid_flags() {
    std::vector<wope::u8> flags(static_cast<wope::usize>(TileId::Count), wope::tile_flag::kNone);
    flags[static_cast<wope::usize>(TileId::WallFence)] = wope::tile_flag::kSolid;
    flags[static_cast<wope::usize>(TileId::StonePillar)] = wope::tile_flag::kSolid;
    flags[static_cast<wope::usize>(TileId::Gravestone)] = wope::tile_flag::kSolid;
    return flags;
}

ArenaLayout build_gothic_arena() {
    ArenaLayout layout{};
    layout.width = kArenaTilesW;
    layout.height = kArenaTilesH;
    layout.solid_flags = build_arena_solid_flags();
    layout.tiles.assign(static_cast<wope::usize>(kArenaTilesW) * kArenaTilesH,
                        static_cast<wope::u16>(TileId::Cobble));

    const wope::i32 cx = static_cast<wope::i32>(kArenaTilesW / 2U);
    const wope::i32 cy = static_cast<wope::i32>(kArenaTilesH / 2U);
    layout.player_spawn = wope::Vec2{
        static_cast<wope::f32>(cx) * static_cast<wope::f32>(kTileSize),
        static_cast<wope::f32>(cy) * static_cast<wope::f32>(kTileSize),
    };

    auto set_tile = [&](wope::i32 tx, wope::i32 ty, TileId id) {
        if (tx < 0 || ty < 0 || tx >= static_cast<wope::i32>(kArenaTilesW) ||
            ty >= static_cast<wope::i32>(kArenaTilesH)) {
            return;
        }
        const auto idx = static_cast<wope::usize>(ty) * kArenaTilesW +
                         static_cast<wope::usize>(tx);
        layout.tiles[idx] = static_cast<wope::u16>(id);
    };

    // 1. Base ground variation: cobblestone courtyard + grassy graveyard quadrants + stone roads.
    for (wope::i32 y = 0; y < static_cast<wope::i32>(kArenaTilesH); ++y) {
        for (wope::i32 x = 0; x < static_cast<wope::i32>(kArenaTilesW); ++x) {
            const wope::u32 h = wope::hash_2d(static_cast<wope::u32>(x), static_cast<wope::u32>(y),
                                              0xC81509U);
            const wope::i32 dx = x - cx;
            const wope::i32 dy = y - cy;
            const wope::i32 dist_sq = dx * dx + dy * dy;

            // Perimeter iron fence wall (2-tile thick border on outer edge = 1 solid tile).
            if (x == 0 || y == 0 || x == static_cast<wope::i32>(kArenaTilesW) - 1 ||
                y == static_cast<wope::i32>(kArenaTilesH) - 1) {
                set_tile(x, y, TileId::WallFence);
                continue;
            }

            // Central blood-moon ritual plaza.
            if (dist_sq <= 30) {
                if (dist_sq >= 22 && dist_sq <= 28) {
                    set_tile(x, y, TileId::RitualFloor);
                } else {
                    set_tile(x, y, TileId::PathStone);
                }
                continue;
            }

            // Cardinal cobblestone avenues leading out from the ritual plaza.
            if (std::abs(dx) <= 2 || std::abs(dy) <= 2) {
                set_tile(x, y, (h % 5U == 0U) ? TileId::CobbleCracked : TileId::PathStone);
                continue;
            }

            // Outer graveyard grass zones with mossy flagstones.
            if (dist_sq > 520) {
                if ((h % 10U) < 6U) {
                    set_tile(x, y, TileId::GrassDark);
                } else if ((h % 10U) < 8U) {
                    set_tile(x, y, TileId::CobbleMoss);
                } else {
                    set_tile(x, y, TileId::CobbleCracked);
                }
            } else {
                const wope::u32 r = h % 12U;
                if (r < 2U) {
                    set_tile(x, y, TileId::CobbleCracked);
                } else if (r == 2U) {
                    set_tile(x, y, TileId::CobbleMoss);
                } else {
                    set_tile(x, y, TileId::Cobble);
                }
            }
        }
    }

    // 2. Symmetric gothic pillars around the courtyard (ample kiting room, clear spawn area).
    const std::array<wope::i32, 4> ring_offsets = {-22, -11, 11, 22};
    for (wope::i32 oy : ring_offsets) {
        for (wope::i32 ox : ring_offsets) {
            if (std::abs(ox) == 11 && std::abs(oy) == 11) {
                set_tile(cx + ox, cy + oy, TileId::StonePillar);
            } else if (std::abs(ox) == 22 && std::abs(oy) == 22) {
                set_tile(cx + ox, cy + oy, TileId::StonePillar);
                set_tile(cx + ox + (ox > 0 ? 2 : -2), cy + oy, TileId::Gravestone);
            } else {
                set_tile(cx + ox, cy + oy, TileId::Gravestone);
            }
        }
    }

    // Extra scattered tombstones near outer graveyard edges (never blocking roads or center).
    const std::array<std::pair<wope::i32, wope::i32>, 16> outer_graves = {{
        {10, 12}, {14, 10}, {66, 12}, {70, 14}, {10, 68}, {14, 70}, {66, 68}, {70, 66},
        {24, 8},  {56, 8},  {24, 72}, {56, 72}, {8, 24},  {8, 56},  {72, 24}, {72, 56},
    }};
    for (const auto& [gx, gy] : outer_graves) {
        set_tile(gx, gy, TileId::Gravestone);
    }

    // 3. Torch brazier spawn points distributed across the arena for loot hunting.
    const std::array<std::pair<wope::i32, wope::i32>, kMaxTorches> torch_tiles = {{
        {cx - 7, cy - 6},  {cx + 7, cy - 6},  {cx - 7, cy + 6},  {cx + 7, cy + 6},
        {cx - 17, cy - 3}, {cx + 17, cy - 3}, {cx - 3, cy - 17}, {cx + 3, cy + 17},
        {cx - 18, cy - 16},{cx + 18, cy - 16},{cx - 18, cy + 16},{cx + 18, cy + 16},
        {cx - 28, cy + 4}, {cx + 28, cy - 4},
    }};
    layout.torch_slots.reserve(torch_tiles.size());
    for (const auto& [tx, ty] : torch_tiles) {
        layout.torch_slots.push_back(wope::Vec2{
            (static_cast<wope::f32>(tx) + 0.5F) * static_cast<wope::f32>(kTileSize),
            (static_cast<wope::f32>(ty) + 0.5F) * static_cast<wope::f32>(kTileSize),
        });
    }

    return layout;
}

wope::Vec2 resolve_circle_tile_collision(const wope::components::TilemapComponent& tilemap,
                                         wope::Vec2 center, wope::f32 radius) noexcept {
    const wope::f32 ts = static_cast<wope::f32>(tilemap.tile_size);
    const wope::f32 min_bound = ts + radius + 1.0F;
    const wope::f32 max_x = static_cast<wope::f32>(tilemap.width - 1U) * ts - radius - 1.0F;
    const wope::f32 max_y = static_cast<wope::f32>(tilemap.height - 1U) * ts - radius - 1.0F;

    center.x = std::clamp(center.x, min_bound, max_x);
    center.y = std::clamp(center.y, min_bound, max_y);

    const wope::i32 min_tx = static_cast<wope::i32>(std::floor((center.x - radius) / ts));
    const wope::i32 max_tx = static_cast<wope::i32>(std::floor((center.x + radius) / ts));
    const wope::i32 min_ty = static_cast<wope::i32>(std::floor((center.y - radius) / ts));
    const wope::i32 max_ty = static_cast<wope::i32>(std::floor((center.y + radius) / ts));

    for (wope::i32 ty = min_ty; ty <= max_ty; ++ty) {
        for (wope::i32 tx = min_tx; tx <= max_tx; ++tx) {
            if (!tilemap.is_tile_solid(tx, ty)) {
                continue;
            }
            const wope::f32 rx0 = static_cast<wope::f32>(tx) * ts;
            const wope::f32 ry0 = static_cast<wope::f32>(ty) * ts;
            const wope::f32 rx1 = rx0 + ts;
            const wope::f32 ry1 = ry0 + ts;

            const wope::f32 closest_x = std::clamp(center.x, rx0, rx1);
            const wope::f32 closest_y = std::clamp(center.y, ry0, ry1);
            const wope::f32 dx = center.x - closest_x;
            const wope::f32 dy = center.y - closest_y;
            const wope::f32 dist_sq = dx * dx + dy * dy;

            if (dist_sq < radius * radius) {
                if (dist_sq > 0.0001F) {
                    const wope::f32 dist = std::sqrt(dist_sq);
                    const wope::f32 push = radius - dist;
                    center.x += (dx / dist) * push;
                    center.y += (dy / dist) * push;
                } else {
                    // Fallback if center is strictly inside a solid tile.
                    const wope::f32 overlap_l = center.x - rx0;
                    const wope::f32 overlap_r = rx1 - center.x;
                    const wope::f32 overlap_t = center.y - ry0;
                    const wope::f32 overlap_b = ry1 - center.y;
                    const wope::f32 min_o =
                        std::min(std::min(overlap_l, overlap_r), std::min(overlap_t, overlap_b));
                    if (min_o == overlap_l) {
                        center.x = rx0 - radius;
                    } else if (min_o == overlap_r) {
                        center.x = rx1 + radius;
                    } else if (min_o == overlap_t) {
                        center.y = ry0 - radius;
                    } else {
                        center.y = ry1 + radius;
                    }
                }
            }
        }
    }

    center.x = std::clamp(center.x, min_bound, max_x);
    center.y = std::clamp(center.y, min_bound, max_y);
    return center;
}

}  // namespace crimson_survivor
