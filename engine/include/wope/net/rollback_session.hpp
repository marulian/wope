#pragma once

/**
 * @file rollback_session.hpp
 * @brief GGPO-style multi-player rollback netcode session driver.
 */

#include <array>
#include <unordered_map>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/net/protocol.hpp"
#include "wope/net/simulation.hpp"
#include "wope/net/snapshot_buffer.hpp"
#include "wope/net/transport.hpp"
#include "wope/platform/input_frame.hpp"

namespace wope::net {

struct RollbackConfig {
    u32 player_count{kDefaultMaxPlayers};
    u32 local_player_index{0U};
    std::array<PeerId, kMaxSupportedPlayers> player_peers{};
    u32 input_delay{2U};
    u32 max_rollback_frames{12U};
    u32 checksum_interval{30U};
};

struct RollbackStats {
    u32 current_tick{0U};
    u32 confirmed_tick{0U};
    u32 rollback_count{0U};
    u32 max_rollback_depth{0U};
    u32 resimulated_ticks{0U};
    u32 desync_count{0U};
    u32 stall_frames{0U};
    i32 frame_advantage{0};
};

class RollbackSession {
public:
    RollbackSession(ISimulation& sim, INetworkTransport& transport, RollbackConfig config);

    void poll_network();
    bool advance_frame(const PlayerInputFrame& local_input);

    [[nodiscard]] const RollbackStats& stats() const noexcept { return stats_; }
    [[nodiscard]] const RollbackConfig& config() const noexcept { return config_; }

private:
    static constexpr usize kInputRingSize = 64U;

    struct InputSlot {
        u32 tick{0U};
        bool confirmed{false};
        bool predicted{false};
        PlayerInputFrame confirmed_frame{};
        PlayerInputFrame predicted_frame{};
    };

    void broadcast_local_inputs();
    void advance_confirmed_ticks();
    void check_desync_for_tick(u32 tick);
    [[nodiscard]] PlayerInputFrame get_or_predict_input(u32 player_index, u32 tick);
    void record_confirmed_input(u32 player_index, u32 tick, const PlayerInputFrame& frame,
                                u32& earliest_mispredicted);

    ISimulation& sim_;
    INetworkTransport& transport_;
    RollbackConfig config_{};
    RollbackStats stats_{};
    SnapshotBuffer snapshots_;

    std::array<std::array<InputSlot, kInputRingSize>, kMaxSupportedPlayers> input_history_{};
    std::array<bool, kMaxSupportedPlayers> has_confirmed_any_{};
    std::array<u32, kMaxSupportedPlayers> newest_confirmed_tick_{};
    std::array<PlayerInputFrame, kMaxSupportedPlayers> newest_confirmed_frame_{};

    std::unordered_map<u32, u64> local_checksums_{};
    std::unordered_map<u32, std::vector<u64>> remote_checksums_{};
    std::vector<NetPacket> rx_scratch_{};
    std::vector<u8> tx_scratch_{};
};

}  // namespace wope::net
