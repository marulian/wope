#pragma once

/**
 * @file tilemap.hpp
 * @brief Grid-based 2D tilemap component with solid-tile lookup.
 */

#include <vector>

#include "wope/core/types.hpp"
#include "wope/renderer/render_types.hpp"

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

    [[nodiscard]] bool is_tile_solid(i32 tx, i32 ty) const noexcept {
        if (!in_bounds(tx, ty)) {
            return true;
        }
        const u16 tile_id = tile_at(tx, ty);
        const usize id_idx = static_cast<usize>(tile_id);
        return id_idx < solid_tiles.size() && solid_tiles[id_idx] != 0;
    }
};

}  // namespace wope::components
