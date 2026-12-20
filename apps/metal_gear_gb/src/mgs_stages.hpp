#pragma once

#include <utility>
#include <vector>

#include "mgs_types.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"

namespace metal_gear {

struct GuardSpawn {
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    FacingDirection initial_facing{FacingDirection::Down};
    std::vector<std::pair<wope::i32, wope::i32>> patrol_tiles{};
};

struct CameraSpawn {
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    wope::f32 base_angle{kPi * 0.5F};
    wope::f32 sweep_half_arc{0.65F};
    wope::f32 sweep_speed{1.0F};
    wope::f32 range{66.0F};
};

struct PickupSpawn {
    wope::i32 tile_x{0};
    wope::i32 tile_y{0};
    PickupKind kind{PickupKind::Ration};
    wope::i32 amount{1};
};

struct StageData {
    const char* name{};
    const char* codec_line1{};
    const char* codec_line2{};
    std::vector<wope::u16> base_tiles{};
    std::vector<wope::u16> fg_tiles{};
    wope::i32 player_tile_x{2};
    wope::i32 player_tile_y{13};
    FacingDirection player_facing{FacingDirection::Right};
    wope::i32 exit_tile_x{22};
    wope::i32 exit_tile_y{2};
    bool start_with_box{false};
    bool start_with_socom{false};
    wope::i32 start_ammo{0};
    wope::i32 start_rations{0};
    std::vector<GuardSpawn> guards{};
    std::vector<CameraSpawn> cameras{};
    std::vector<PickupSpawn> pickups{};
};

[[nodiscard]] wope::u32 get_stage_count() noexcept;
[[nodiscard]] StageData build_stage(wope::u32 index);

}  // namespace metal_gear
