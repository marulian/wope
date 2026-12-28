#pragma once

#include <array>
#include <vector>

#include "f1_types.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/math/sdf2d.hpp"
#include "wope/math/spline2d.hpp"
#include "wope/renderer/render_types.hpp"

namespace f1_racer {

inline constexpr wope::u32 kSplineSamples = 256U;

struct TrackPalette {
    wope::Color turf_a{};
    wope::Color turf_b{};
    wope::Color gravel_a{};
    wope::Color gravel_b{};
    wope::Color asphalt_a{};
    wope::Color asphalt_b{};
    wope::Color groove{};
    wope::Color line_white{};
    wope::Color kerb_a{};
    wope::Color kerb_b{};
    wope::Color barrier_a{};
    wope::Color barrier_b{};
    wope::Color water_a{};
    wope::Color water_b{};
    wope::Color accent_a{};
    wope::Color accent_b{};
    bool has_water_backdrop{false};
    bool is_ice_track{false};
    TrackTheme theme{TrackTheme::Park};
};

struct SplineSample {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::Vec2 tangent{1.0F, 0.0F};
    wope::Vec2 normal{0.0F, 1.0F};
    wope::f32 arc_s{0.0F};
    wope::f32 curvature{0.0F};
    wope::f32 half_width{32.0F};
    bool is_bridge{false};
    wope::u8 layer{kTrackLayerGround};
    wope::f32 elevation{0.0F};
};

inline constexpr wope::u8 kTrackCellBridge = 1U << 0U;
inline constexpr wope::u8 kTrackCellOverpass = 1U << 1U;

struct TrackCell {
    wope::u16 nearest_sample{0U};
    wope::i16 signed_offset_q{0};
    SurfaceType surface{SurfaceType::Grass};
    wope::u8 flags{0U};
};

struct GridSlot {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::f32 heading{0.0F};
    wope::f32 spline_s{0.0F};
    wope::u8 layer{kTrackLayerGround};
};

inline constexpr wope::u8 kPropGrandstand = 0U;
inline constexpr wope::u8 kPropTree = 1U;
inline constexpr wope::u8 kPropPitGarage = 2U;
inline constexpr wope::u8 kPropBuilding = 3U;
inline constexpr wope::u8 kPropScenic = 4U;
inline constexpr wope::u8 kPropBridgePylon = 5U;

struct TrackProp {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::Vec2 size{0.0F, 0.0F};
    wope::u8 kind{0U};     // 0=Grandstand, 1=Tree, 2=PitGarage, 3=Building, 4=Scenic, 5=BridgePylon
    wope::u8 variant{0U};  // Theme-specific visual variant
};

using IslandZone = wope::OrganicZone2D;

inline constexpr wope::u8 kDestructibleCone = 0U;
inline constexpr wope::u8 kDestructibleBollard = 1U;
inline constexpr wope::u8 kDestructibleCrate = 2U;
inline constexpr wope::u8 kDestructibleThemeCluster = 3U;
inline constexpr wope::u8 kDestructibleTireStack = 4U;
inline constexpr wope::u8 kDestructibleSponsorBoard = 5U;
inline constexpr wope::u8 kDestructibleFuelDrum = 6U;
inline constexpr wope::u8 kDestructibleKindCount = 7U;

struct DestructiblePropDef {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::f32 heading{0.0F};
    wope::f32 radius{5.0F};
    wope::u8 kind{0U};  // 0=Cone, 1=Bollard, 2=Crate, 3=ThemeCluster, 4=TireStack, 5=SponsorBoard, 6=FuelDrum
    wope::u8 layer{kTrackLayerGround};
};

struct GoalSpectator {
    wope::Vec2 pos{0.0F, 0.0F};
    wope::f32 side{1.0F};  // -1 = north/left of tangent, +1 = south/right
    wope::Color shirt_color{};
    wope::Color head_color{};
    wope::Color accent_color{};  // hat / beanie / flag pennant
    wope::f32 phase{0.0F};
    bool has_flag{false};
    wope::u8 winter_gear{0U};
};

struct GoalFenceSegment {
    wope::Vec2 start{0.0F, 0.0F};
    wope::Vec2 end{0.0F, 0.0F};
    wope::f32 side{1.0F};
};

struct TrackQueryResult {
    SurfaceType surface{SurfaceType::Grass};
    wope::u16 nearest_sample{0U};
    wope::f32 spline_s{0.0F};
    wope::f32 signed_offset{0.0F};
    wope::Vec2 tangent{1.0F, 0.0F};
    wope::Vec2 normal{0.0F, 1.0F};
    wope::f32 corridor_half_width{48.0F};
    bool on_bridge{false};
    wope::u8 layer{kTrackLayerGround};
    wope::f32 elevation{0.0F};
};

using BarrierQueryResult = wope::SdfSample2D;

struct TrackData {
    CircuitId id{CircuitId::Monza};
    CupId cup{CupId::Classic};
    const char* name{};
    const char* short_name{};
    const char* subtitle{};
    TrackPalette palette{};
    wope::f32 road_half_width{32.0F};
    wope::f32 kerb_width{4.0F};
    wope::f32 gravel_margin{10.0F};
    wope::f32 corridor_half_width{48.0F};
    wope::f32 total_length{0.0F};
    bool has_overpass{false};
    wope::ClosedSpline2D spline{};
    std::vector<SplineSample> samples{};
    std::array<GridSlot, kCarCount> grid_slots{};
    std::vector<IslandZone> land_zones{};
    std::vector<IslandZone> feature_zones{};
    std::vector<TrackProp> props{};
    std::vector<DestructiblePropDef> destructibles{};
    std::vector<GoalSpectator> goal_spectators{};
    std::vector<GoalFenceSegment> goal_fences{};
    std::vector<TrackCell> grid{};
    std::vector<TrackCell> overpass_grid{};
    wope::SignedDistanceField2D barrier_sdf{};
    wope::SignedDistanceField2D overpass_barrier_sdf{};

    [[nodiscard]] TrackQueryResult sample_at(
        wope::Vec2 world_pos, wope::u8 layer = kTrackLayerGround) const noexcept;
    [[nodiscard]] BarrierQueryResult sample_barrier(
        wope::Vec2 world_pos, wope::u8 layer = kTrackLayerGround) const noexcept;
    [[nodiscard]] SplineSample sample_at_distance(wope::f32 s) const noexcept;
    [[nodiscard]] wope::f32 land_signed_distance(wope::Vec2 world_pos) const noexcept;
    [[nodiscard]] wope::f32 feature_signed_distance(wope::Vec2 world_pos) const noexcept;
};

[[nodiscard]] TrackData build_track(CircuitId id);

}  // namespace f1_racer
