#pragma once

/**
 * @file system.hpp
 * @brief Base interface and execution phases for ECS systems.
 *
 * TODO(Phase 2): Add optional context/event-bus access and fixed-timestep phase scheduling.
 */

#include <entt/fwd.hpp>

#include "wope/core/types.hpp"

namespace wope::ecs {

enum class SystemPhase {
    Startup,
    Input,
    FixedUpdate,
    Update,
    Render,
    Shutdown
};

class ISystem {
public:
    virtual ~ISystem() = default;

    virtual void update(entt::registry& registry, f32 dt) = 0;
};

}  // namespace wope::ecs
