#include "cs_arena.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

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

    // 4. Abundant destructible gothic environment props (crates, explosive cursed barrels,
    // bone urns, and cracked gravestones) spaced cleanly across the courtyard & graveyard.
    struct PropTileSpec {
        wope::i32 tx;
        wope::i32 ty;
        DestructiblePropKind kind;
    };
    const std::array<PropTileSpec, kMaxDestructibleProps> prop_tiles = {{
        // Inner courtyard ring (outside spawn clear zone & cardinal test corridor)
        {cx - 6, cy - 4, DestructiblePropKind::WoodenCrate},
        {cx + 6, cy - 5, DestructiblePropKind::CursedBarrel},
        {cx - 6, cy + 4, DestructiblePropKind::CursedBarrel},
        {cx + 6, cy + 5, DestructiblePropKind::BoneUrn},
        {cx - 4, cy - 8, DestructiblePropKind::BoneUrn},
        {cx + 4, cy + 8, DestructiblePropKind::WoodenCrate},
        // Mid courtyard & gothic pillar flanks
        {cx - 13, cy - 9, DestructiblePropKind::WoodenCrate},
        {cx + 13, cy - 9, DestructiblePropKind::BoneUrn},
        {cx - 13, cy + 9, DestructiblePropKind::BoneUrn},
        {cx + 13, cy + 9, DestructiblePropKind::WoodenCrate},
        {cx - 9, cy - 14, DestructiblePropKind::CursedBarrel},
        {cx + 9, cy - 14, DestructiblePropKind::CrackedGravestone},
        {cx - 9, cy + 14, DestructiblePropKind::CrackedGravestone},
        {cx + 9, cy + 14, DestructiblePropKind::CursedBarrel},
        {cx - 16, cy + 3, DestructiblePropKind::WoodenCrate},
        {cx + 16, cy + 4, DestructiblePropKind::CursedBarrel},
        // Outer graveyard quadrants & avenues
        {cx - 24, cy - 14, DestructiblePropKind::CrackedGravestone},
        {cx + 24, cy - 14, DestructiblePropKind::WoodenCrate},
        {cx - 24, cy + 14, DestructiblePropKind::WoodenCrate},
        {cx + 24, cy + 14, DestructiblePropKind::CrackedGravestone},
        {cx - 15, cy - 24, DestructiblePropKind::BoneUrn},
        {cx + 15, cy - 24, DestructiblePropKind::CursedBarrel},
        {cx - 15, cy + 24, DestructiblePropKind::CursedBarrel},
        {cx + 15, cy + 24, DestructiblePropKind::BoneUrn},
        {cx - 27, cy - 6, DestructiblePropKind::CrackedGravestone},
        {cx + 27, cy + 6, DestructiblePropKind::CrackedGravestone},
    }};
    layout.prop_slots.reserve(prop_tiles.size());
    for (const auto& pt : prop_tiles) {
        layout.prop_slots.push_back(DestructiblePropSlot{
            .pos =
                wope::Vec2{
                    (static_cast<wope::f32>(pt.tx) + 0.5F) * static_cast<wope::f32>(kTileSize),
                    (static_cast<wope::f32>(pt.ty) + 0.5F) * static_cast<wope::f32>(kTileSize),
                },
            .kind = pt.kind,
        });
    }

    return layout;
}

}  // namespace crimson_survivor
