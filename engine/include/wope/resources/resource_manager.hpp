#pragma once

/**
 * @file resource_manager.hpp
 * @brief Asset caching and lifetime coordinator.
 *
 * TODO(Phase 4): Integrate entt::resource_cache and entt::hashed_string keyed loaders
 *                for textures, meshes, shaders, audio clips, and scenes.
 */

#include "wope/core/types.hpp"

namespace wope {

class ResourceManager : NonCopyable {
public:
    ResourceManager() = default;
    ~ResourceManager() = default;
};

}  // namespace wope
