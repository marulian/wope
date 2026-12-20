#pragma once

/**
 * @file tilemap.hpp
 * @brief Grid-based 2D tilemap component with solid-tile lookup.
 */

#include <vector>

#include "wope/core/types.hpp"
#include "wope/renderer/render_types.hpp"

namespace wope::tile_flag {

inline constexpr u8 kNone = 0U;
inline constexpr u8 kSolid = 1U << 0U;
inline constexpr u8 kBlocksStanding = 1U << 1U;
inline constexpr u8 kBlocksVision = 1U << 2U;
inline constexpr u8 kLowCover = 1U << 3U;
inline constexpr u8 kNoisy = 1U << 4U;
inline constexpr u8 kCustom0 = 1U << 5U;
inline constexpr u8 kCustom1 = 1U << 6U;
inline constexpr u8 kCustom2 = 1U << 7U;

}  // namespace wope::tile_flag

namespace wope::components {

struct TilemapComponent {
    u32 width{0};
    u32 height{0};
    u32 tile_size{16};
    TextureHandle tileset{};
    u32 tileset_columns{1};
    i32 sort_layer{-100};
    std::vector<u16> tiles{};
    std::vector<u8> solid_tiles{};
    bool transparent_zero{false};

    [[nodiscard]] bool in_bounds(i32 tx, i32 ty) const noexcept {
        return tx >= 0 && ty >= 0 && tx < static_cast<i32>(width) &&
               ty < static_cast<i32>(height);
    }

    [[nodiscard]] u16 tile_at(i32 tx, i32 ty) const noexcept {
        if (!in_bounds(tx, ty)) {
            return 0;
        }
        const usize idx = static_cast<usize>(ty) * static_cast<usize>(width) +
                          static_cast<usize>(tx);
        return idx < tiles.size() ? tiles[idx] : 0;
    }

    [[nodiscard]] u8 tile_flags_at(i32 tx, i32 ty) const noexcept {
        if (!in_bounds(tx, ty)) {
            return static_cast<u8>(tile_flag::kSolid | tile_flag::kBlocksVision);
        }
        const u16 tile_id = tile_at(tx, ty);
        const usize id_idx = static_cast<usize>(tile_id);
        return id_idx < solid_tiles.size() ? solid_tiles[id_idx] : tile_flag::kNone;
    }

    [[nodiscard]] bool has_tile_flag(i32 tx, i32 ty, u8 mask) const noexcept {
        return (tile_flags_at(tx, ty) & mask) != 0U;
    }

    [[nodiscard]] bool is_tile_solid(i32 tx, i32 ty) const noexcept {
        return has_tile_flag(tx, ty, tile_flag::kSolid);
    }
};

}  // namespace wope::components
