#pragma once

/**
 * @file registry_utils.hpp
 * @brief Deterministic EnTT registry utilities for sorted iteration, safe bulk destruction,
 *        and singleton component lookup with zero steady-state heap allocations.
 */

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <entt/entity/entity.hpp>
#include <entt/entity/registry.hpp>
#include <span>
#include <utility>
#include <vector>

#include "wope/core/types.hpp"

namespace wope::ecs {

/// Deterministic `(key, entity)` pair for stable ECS iteration across rollback snapshots.
template <typename Key = u32>
struct SortedEntity {
    Key key{};
    entt::entity entity{entt::null};
};

namespace detail {

template <typename Key>
[[nodiscard]] constexpr bool sorted_entity_less(const SortedEntity<Key>& a,
                                                const SortedEntity<Key>& b) noexcept {
    if (a.key < b.key) {
        return true;
    }
    if (b.key < a.key) {
        return false;
    }
    return entt::to_integral(a.entity) < entt::to_integral(b.entity);
}

}  // namespace detail

/// Collects all entities matching `Comps...` into `scratch` (reusing its existing capacity for
/// zero steady-state allocations) and sorts deterministically by `(key, entity_id)`.
/// `key_fn` may accept either `(entt::entity)` or `(entt::entity, const Comps&...)`.
template <typename... Comps, typename Key, typename KeyFn>
void collect_sorted_entities(const entt::registry& reg, std::vector<SortedEntity<Key>>& scratch,
                             KeyFn&& key_fn) {
    static_assert(sizeof...(Comps) > 0U,
                  "collect_sorted_entities requires at least one component type");
    scratch.clear();
    const auto view = reg.view<const Comps...>();
    for (const entt::entity e : view) {
        Key key{};
        if constexpr (std::invocable<KeyFn&, entt::entity, const Comps&...>) {
            key = static_cast<Key>(key_fn(e, view.template get<const Comps>(e)...));
        } else {
            key = static_cast<Key>(key_fn(e));
        }
        scratch.push_back(SortedEntity<Key>{key, e});
    }
    std::sort(scratch.begin(), scratch.end(), detail::sorted_entity_less<Key>);
}

/// Zero-heap-allocation fixed-buffer overload. Collects up to `out.size()` entities matching
/// `Comps...`, sorts the written prefix deterministically by `(key, entity_id)`, and returns
/// the number of entries written.
template <typename... Comps, typename Key, typename KeyFn>
[[nodiscard]] usize collect_sorted_entities(const entt::registry& reg,
                                            std::span<SortedEntity<Key>> out, KeyFn&& key_fn) {
    static_assert(sizeof...(Comps) > 0U,
                  "collect_sorted_entities requires at least one component type");
    if (out.empty()) {
        return 0U;
    }
    usize count = 0U;
    const auto view = reg.view<const Comps...>();
    for (const entt::entity e : view) {
        if (count >= out.size()) {
            break;
        }
        Key key{};
        if constexpr (std::invocable<KeyFn&, entt::entity, const Comps&...>) {
            key = static_cast<Key>(key_fn(e, view.template get<const Comps>(e)...));
        } else {
            key = static_cast<Key>(key_fn(e));
        }
        out[count++] = SortedEntity<Key>{key, e};
    }
    std::sort(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(count),
              detail::sorted_entity_less<Key>);
    return count;
}

/// Convenience fixed-array overload forwarding to the `std::span` zero-heap-allocation overload.
template <typename... Comps, typename Key, usize N, typename KeyFn>
[[nodiscard]] usize collect_sorted_entities(const entt::registry& reg,
                                            std::array<SortedEntity<Key>, N>& out,
                                            KeyFn&& key_fn) {
    return collect_sorted_entities<Comps...>(reg, std::span<SortedEntity<Key>>{out},
                                             std::forward<KeyFn>(key_fn));
}

/// Safely destroys all entities owning all `Comps...` via deferred collection (never invalidating
/// active EnTT views). Pass a caller-owned `scratch` vector for zero steady-state allocations.
template <typename... Comps>
void destroy_all_with(entt::registry& reg, std::vector<entt::entity>* scratch = nullptr) {
    static_assert(sizeof...(Comps) > 0U,
                  "destroy_all_with requires at least one component type");
    std::vector<entt::entity> local_scratch{};
    std::vector<entt::entity>& to_destroy = (scratch != nullptr) ? *scratch : local_scratch;
    to_destroy.clear();
    const auto view = reg.view<const Comps...>();
    for (const entt::entity e : view) {
        to_destroy.push_back(e);
    }
    for (const entt::entity e : to_destroy) {
        if (reg.valid(e)) {
            reg.destroy(e);
        }
    }
}

/// Returns the entity owning singleton component `Comp`, or `entt::null` if none exists.
template <typename Comp>
[[nodiscard]] inline entt::entity find_singleton_entity(const entt::registry& reg) noexcept {
    const auto view = reg.view<const Comp>();
    for (const entt::entity e : view) {
        return e;
    }
    return entt::null;
}

/// Returns a mutable pointer to singleton component `Comp`, or `nullptr` if none exists.
template <typename Comp>
[[nodiscard]] inline Comp* find_singleton(entt::registry& reg) noexcept {
    auto view = reg.view<Comp>();
    for (const entt::entity e : view) {
        return &view.template get<Comp>(e);
    }
    return nullptr;
}

/// Returns a const pointer to singleton component `Comp`, or `nullptr` if none exists.
template <typename Comp>
[[nodiscard]] inline const Comp* find_singleton(const entt::registry& reg) noexcept {
    const auto view = reg.view<const Comp>();
    for (const entt::entity e : view) {
        return &view.template get<const Comp>(e);
    }
    return nullptr;
}

}  // namespace wope::ecs
