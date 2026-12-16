#pragma once

/**
 * @file snapshot_buffer.hpp
 * @brief Fixed-capacity circular snapshot buffer for GGPO-style rollback and resimulation.
 */

#include <vector>

#include "wope/core/types.hpp"
#include "wope/net/simulation.hpp"

namespace wope::net {

struct StateSnapshot {
    u32 tick{0U};
    u64 hash{0ULL};
    bool valid{false};
    std::vector<u8> data{};
};

class SnapshotBuffer {
public:
    explicit SnapshotBuffer(usize capacity = 16U);

    u64 save(u32 tick, const ISimulation& sim);
    [[nodiscard]] bool load(u32 tick, ISimulation& sim) const;
    [[nodiscard]] const StateSnapshot* find(u32 tick) const noexcept;
    [[nodiscard]] bool has_tick(u32 tick) const noexcept;
    [[nodiscard]] usize capacity() const noexcept { return slots_.size(); }
    void clear() noexcept;

private:
    std::vector<StateSnapshot> slots_{};
};

}  // namespace wope::net
