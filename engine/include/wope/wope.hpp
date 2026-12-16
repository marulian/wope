#pragma once

/**
 * @file wope.hpp
 * @brief Convenience umbrella header for WOPE engine consumers (apps and games).
 */

#include "wope/core/application.hpp"
#include "wope/core/assert.hpp"
#include "wope/core/events.hpp"
#include "wope/core/log.hpp"
#include "wope/core/rng.hpp"
#include "wope/core/time.hpp"
#include "wope/core/types.hpp"

#include "wope/ecs/collision_events.hpp"
#include "wope/ecs/components/camera.hpp"
#include "wope/ecs/components/physics2d.hpp"
#include "wope/ecs/components/renderable.hpp"
#include "wope/ecs/components/sprite.hpp"
#include "wope/ecs/components/tag.hpp"
#include "wope/ecs/components/tilemap.hpp"
#include "wope/ecs/components/transform.hpp"
#include "wope/ecs/system.hpp"
#include "wope/ecs/systems/collider_debug_render_system.hpp"
#include "wope/ecs/systems/collision_system.hpp"
#include "wope/ecs/systems/render_system.hpp"
#include "wope/ecs/systems/sprite_animation_system.hpp"
#include "wope/ecs/systems/transform_system.hpp"
#include "wope/ecs/world.hpp"

#include "wope/math/math.hpp"
#include "wope/net/loopback_transport.hpp"
#include "wope/net/protocol.hpp"
#include "wope/net/rollback_session.hpp"
#include "wope/net/serializer.hpp"
#include "wope/net/session_manager.hpp"
#include "wope/net/simulation.hpp"
#include "wope/net/snapshot_buffer.hpp"
#include "wope/net/transport.hpp"
#include "wope/net/udp_transport.hpp"
#include "wope/platform/input.hpp"
#include "wope/platform/input_frame.hpp"
#include "wope/platform/window.hpp"
#include "wope/renderer/render_types.hpp"
#include "wope/renderer/renderer.hpp"
#include "wope/scene/scene.hpp"
