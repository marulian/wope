#pragma once

/**
 * @file events.hpp
 * @brief Engine event bus built on top of EnTT's signal dispatcher.
 *
 * TODO(Phase 1): Add per-frame deferred queue flushing and typed subscription helpers.
 */

#include <entt/signal/dispatcher.hpp>

#include "wope/core/types.hpp"

namespace wope {

class EventBus : NonCopyable {
public:
    EventBus() = default;
    ~EventBus() = default;

    [[nodiscard]] entt::dispatcher& dispatcher() noexcept { return dispatcher_; }
    [[nodiscard]] const entt::dispatcher& dispatcher() const noexcept { return dispatcher_; }

    template <typename Event, typename... Args>
    void emit(Args&&... args) {
        dispatcher_.trigger<Event>(std::forward<Args>(args)...);
    }

    template <typename Event, typename... Args>
    void enqueue(Args&&... args) {
        dispatcher_.enqueue<Event>(std::forward<Args>(args)...);
    }

    void flush() { dispatcher_.update(); }

private:
    entt::dispatcher dispatcher_{};
};

}  // namespace wope
