#pragma once

/**
 * @file world.hpp
 * @brief ECS World owning the primary entt::registry and phase-ordered systems.
 */

#include <array>
#include <entt/entity/registry.hpp>
#include <memory>
#include <utility>
#include <vector>

#include "wope/core/time.hpp"
#include "wope/core/types.hpp"
#include "wope/ecs/system.hpp"

namespace wope::ecs {

using Entity = entt::entity;

class World : NonCopyable {
public:
    World();
    ~World() = default;

    [[nodiscard]] entt::registry& registry() noexcept { return registry_; }
    [[nodiscard]] const entt::registry& registry() const noexcept { return registry_; }

    void set_time(const TimeStep& time) noexcept;
    [[nodiscard]] const TimeStep& time() const noexcept;

    /// Copies TransformComponent into PreviousTransformComponent and clears `snap` before a fixed tick.
    void capture_previous_transforms() noexcept;
    /// Copies TransformComponent into PreviousTransformComponent and sets `snap = true` (resets/teleports).
    void snap_previous_transforms() noexcept;

    Entity create_entity();
    void destroy_entity(Entity entity);
    void clear();

    template <typename T, typename... Args>
    T& add_system(SystemPhase phase, Args&&... args) {
        auto system = std::make_unique<T>(std::forward<Args>(args)...);
        T* raw = system.get();
        systems_[static_cast<usize>(phase)].push_back(std::move(system));
        return *raw;
    }

    void run_phase(SystemPhase phase, f32 dt);

private:
    static constexpr usize kPhaseCount = static_cast<usize>(SystemPhase::Shutdown) + 1U;
    entt::registry registry_{};
    std::array<std::vector<std::unique_ptr<ISystem>>, kPhaseCount> systems_{};
};

}  // namespace wope::ecs
