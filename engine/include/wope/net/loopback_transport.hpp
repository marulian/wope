#pragma once

/**
 * @file loopback_transport.hpp
 * @brief Deterministic in-memory network simulator (latency, jitter, packet loss) for CI/testing.
 */

#include <span>
#include <vector>

#include "wope/core/rng.hpp"
#include "wope/core/types.hpp"
#include "wope/net/transport.hpp"

namespace wope::net {

struct SimulatedLinkConfig {
    u32 base_latency_ms{60U};
    u32 jitter_ms{15U};
    f32 packet_loss_rate{0.10F};
    u64 rng_seed{0xD00DFEEDULL};
};

class LoopbackNetwork {
public:
    explicit LoopbackNetwork(SimulatedLinkConfig config = {});

    void advance_time_ms(u32 delta_ms) noexcept { now_ms_ += delta_ms; }
    [[nodiscard]] u32 now_ms() const noexcept { return now_ms_; }
    [[nodiscard]] u32 simulated_rtt_ms() const noexcept { return config_.base_latency_ms * 2U; }

    void send(PeerId from, PeerId to, std::span<const u8> payload);
    void drain_for_peer(PeerId peer, std::vector<NetPacket>& out);

private:
    struct InFlightPacket {
        PeerId from{kInvalidPeerId};
        PeerId to{kInvalidPeerId};
        u32 deliver_at_ms{0U};
        std::vector<u8> payload{};
    };

    SimulatedLinkConfig config_{};
    DeterministicRng rng_{};
    u32 now_ms_{0U};
    std::vector<InFlightPacket> queue_{};
};

class LoopbackTransport final : public INetworkTransport {
public:
    LoopbackTransport(LoopbackNetwork& network, PeerId local_id);

    [[nodiscard]] PeerId local_peer_id() const noexcept override { return local_id_; }
    bool send_unreliable(PeerId to_peer, std::span<const u8> payload) override;
    void poll_packets(std::vector<NetPacket>& out_packets) override;
    [[nodiscard]] u32 peer_rtt_ms(PeerId peer) const noexcept override;

private:
    LoopbackNetwork& network_;
    PeerId local_id_{kInvalidPeerId};
};

}  // namespace wope::net
