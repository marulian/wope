#pragma once

/**
 * @file scene.hpp
 * @brief Scene container owning an ECS World and managing load/unload lifecycle.
 *
 * TODO(Phase 4): Add scene serialization/deserialization and active scene transitions.
 */

#include <string>

#include "wope/core/types.hpp"
#include "wope/ecs/world.hpp"

namespace wope {

class Scene : NonCopyable {
public:
    explicit Scene(std::string name = "Untitled Scene");
    virtual ~Scene() = default;

    virtual void on_load() {}
    virtual void on_unload() {}

    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] ecs::World& world() noexcept { return world_; }
    [[nodiscard]] const ecs::World& world() const noexcept { return world_; }

private:
    std::string name_{};
    ecs::World world_{};
};

}  // namespace wope
