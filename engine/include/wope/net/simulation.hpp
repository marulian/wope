#pragma once

/**
 * @file simulation.hpp
 * @brief Deterministic fixed-tick simulation boundary for rollback multiplayer.
 */

#include <span>

#include "wope/core/types.hpp"
#include "wope/net/serializer.hpp"
#include "wope/platform/input_frame.hpp"

namespace wope::net {

inline constexpr u32 kDefaultMaxPlayers = 4U;
inline constexpr u32 kMaxSupportedPlayers = 8U;

struct TickContext {
    u32 tick{0U};
    bool is_resimulating{false};
    u8 disconnected_mask{0U};
};

class ISimulation {
public:
    virtual ~ISimulation() = default;

    /// Advance the simulation by one fixed tick using inputs for players [0..N-1].
    virtual void advance_tick(u32 tick, std::span<const PlayerInputFrame> inputs) = 0;

    /// Context-aware tick entry point supplying resimulation and disconnect state.
    virtual void advance_tick_with_context(const TickContext& ctx,
                                           std::span<const PlayerInputFrame> inputs) {
        advance_tick(ctx.tick, inputs);
    }

    /// Deterministically serialize the complete simulation state for rollback/desync checks.
    virtual void save_state(ByteWriter& writer) const = 0;

    /// Restore simulation state from a previously saved ByteReader stream.
    [[nodiscard]] virtual bool load_state(ByteReader& reader) = 0;
};

[[nodiscard]] u64 compute_simulation_hash(const ISimulation& sim);

}  // namespace wope::net
