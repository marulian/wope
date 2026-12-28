#pragma once

#include <array>
#include <vector>

#include "f1_3d_types.hpp"
#include "f1_tracks.hpp"
#include "f1_types.hpp"
#include "wope/core/types.hpp"
#include "wope/math/math.hpp"
#include "wope/renderer/render_types.hpp"
#include "wope/renderer/renderer3d.hpp"

namespace f1_racer_3d {

/// Multi-part articulated 3D Formula 1 car geometry oriented along +X (nose at +X, rear wing at -X).
struct F1CarMeshParts {
    wope::Mesh3D chassis{};
    wope::Mesh3D rear_wing_flap{};  // Pivoted at local origin for smooth DRS open/close actuation
    wope::Mesh3D driver_helmet{};   // Pivoted at local origin for steering look & lateral G tilt
    wope::Mesh3D rear_light{};      // Emissive rear crash-box rain / ERS / braking LED
    wope::Mesh3D brake_glow{};      // Emissive glowing hot brake disc ring inside wheel hubs
    wope::Mesh3D wheel_front{};
    wope::Mesh3D wheel_rear{};
    wope::Mesh3D ers_flame{};
    wope::Mesh3D wreck{};
};

/// Procedural 3D textures shared across circuits and props.
struct F1Textures3D {
    wope::Texture3D skyscraper{};
    wope::Texture3D grandstand{};
    wope::Texture3D pit_garage{};
    wope::Texture3D barrier{};
    wope::Texture3D bridge_rail{};
};

/// Reusable static & articulated 3D prop meshes covering all 12 circuit themes, destructibles, spectators, and birds.
struct F1AssetLibrary3D {
    std::array<F1CarMeshParts, f1_racer::kCarCount> cars{};
    F1Textures3D textures{};

    // Trackside structures (split into textured facades/tiers vs clean roofs).
    wope::Mesh3D grandstand_structure{};
    wope::Mesh3D grandstand_tiers{};
    wope::Mesh3D pit_garage_walls{};
    wope::Mesh3D pit_garage_roof{};
    wope::Mesh3D bridge_pylon{};

    // Trees / flora.
    wope::Mesh3D tree_oak{};
    wope::Mesh3D tree_pine{};
    wope::Mesh3D tree_snow_pine{};
    wope::Mesh3D tree_palm{};
    wope::Mesh3D tree_cactus{};

    // Theme buildings & landmarks.
    wope::Mesh3D city_tower_shaft{};
    wope::Mesh3D city_tower_roof_helipad{};
    wope::Mesh3D city_tower_roof_penthouse{};
    wope::Mesh3D village_cottage{};
    wope::Mesh3D beach_hut{};
    wope::Mesh3D desert_mesa{};
    wope::Mesh3D mountain_peak{};
    wope::Mesh3D volcano_spire{};
    wope::Mesh3D cloud_puff{};
    wope::Mesh3D planet_body{};
    wope::Mesh3D planet_ring{};

    // Scenic landmarks (with animated sub-parts for windmills, lighthouse, fountain, and volcano vents).
    wope::Mesh3D park_fountain{};
    wope::Mesh3D park_fountain_spray{};
    wope::Mesh3D park_flowerbed{};
    wope::Mesh3D beach_umbrella{};
    wope::Mesh3D windmill_tower{};
    wope::Mesh3D windmill_sails{};
    wope::Mesh3D lighthouse{};
    wope::Mesh3D lighthouse_lamp{};
    wope::Mesh3D lighthouse_beam{};
    wope::Mesh3D volcano_vent{};
    wope::Mesh3D volcano_vent_lava{};
    wope::Mesh3D cloud_temple{};
    wope::Mesh3D asteroid{};
    wope::Mesh3D igloo{};
    wope::Mesh3D alpine_chalet{};
    wope::Mesh3D boulder{};

    // Destructibles (all 7 distinct kinds: 0=Cone, 1=Bollard, 2=Crate, 3=ThemeCluster, 4=TireStack, 5=SponsorBoard, 6=FuelDrum).
    wope::Mesh3D prop_cone{};
    wope::Mesh3D prop_bollard{};
    wope::Mesh3D prop_crate{};
    wope::Mesh3D prop_cluster{};
    wope::Mesh3D prop_tire_stack{};
    wope::Mesh3D prop_sponsor_board{};
    wope::Mesh3D prop_fuel_drum{};

    // Living world & FX meshes.
    wope::Mesh3D spectator_body{};
    wope::Mesh3D spectator_flag{};
    wope::Mesh3D bird_body{};
    wope::Mesh3D bird_wing{};
    wope::Mesh3D fireball_outer{};
    wope::Mesh3D fireball_core{};
    wope::Mesh3D unit_cube{};
    wope::Mesh3D skid_quad{};
};

/// Precomputed 3D placement entry for a single static TrackProp (fast distance culling per frame).
struct PropInstance3D {
    wope::Vec3 world_pos{0.0F, 0.0F, 0.0F};
    wope::Vec2 half_extents_xz{1.0F, 1.0F};
    wope::f32 yaw{0.0F};
    wope::f32 cull_radius{4.0F};
    wope::u8 kind{0U};
    wope::u8 variant{0U};
};

/// Baked 3D circuit geometry & ground surface texture for one circuit + weather combination.
struct CircuitScene3D {
    f1_racer::CircuitId circuit_id{f1_racer::CircuitId::Monza};
    f1_racer::WeatherType weather{f1_racer::WeatherType::Sunshine};
    f1_racer::TrackTheme theme{f1_racer::TrackTheme::Park};

    wope::Texture3D ground_texture{};
    wope::Mesh3D ground_mesh{};
    wope::Mesh3D kerbs_mesh{};
    wope::Mesh3D barriers_mesh{};
    wope::Mesh3D bridge_deck_mesh{};
    wope::Mesh3D bridges_mesh{};
    wope::Mesh3D overpass_mesh{};
    wope::Mesh3D overpass_rails_mesh{};
    wope::Mesh3D gantry_mesh{};
    wope::Mesh3D fences_mesh{};

    // World-space positions for the 5 start/finish overhead countdown light pods.
    std::array<wope::Vec3, 5> gantry_lights{};
    wope::f32 gantry_yaw{0.0F};

    // Distance-cullable static prop instances mirroring TrackData::props.
    std::vector<PropInstance3D> props{};
};

[[nodiscard]] F1AssetLibrary3D build_f1_asset_library_3d();

[[nodiscard]] wope::Texture3D build_circuit_ground_texture_3d(
    const f1_racer::TrackData& track, f1_racer::WeatherType weather);

[[nodiscard]] CircuitScene3D build_circuit_scene_3d(const f1_racer::TrackData& track,
                                                    f1_racer::WeatherType weather);

}  // namespace f1_racer_3d
