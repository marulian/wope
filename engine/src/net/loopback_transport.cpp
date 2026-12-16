#include "wope/net/loopback_transport.hpp"

#include <algorithm>

namespace wope::net {

LoopbackNetwork::LoopbackNetwork(SimulatedLinkConfig config)
    : config_(config), rng_(config.rng_seed) {}

void LoopbackNetwork::send(PeerId from, PeerId to, std::span<const u8> payload) {
    const f32 loss = std::clamp(config_.packet_loss_rate, 0.0F, 1.0F);
    if (loss > 0.0F && rng_.next_unit_f32() < loss) {
        return;
    }

    const u32 jitter =
        config_.jitter_ms > 0U ? rng_.next_range(config_.jitter_ms + 1U) : 0U;
    queue_.push_back(InFlightPacket{
        .from = from,
        .to = to,
        .deliver_at_ms = now_ms_ + config_.base_latency_ms + jitter,
        .payload = std::vector<u8>(payload.begin(), payload.end()),
    });
}

void LoopbackNetwork::drain_for_peer(PeerId peer, std::vector<NetPacket>& out) {
    usize write_idx = 0U;
    for (usize i = 0U; i < queue_.size(); ++i) {
        auto& item = queue_[i];
        if (item.to == peer && item.deliver_at_ms <= now_ms_) {
            out.push_back(NetPacket{
                .from_peer = item.from,
                .payload = std::move(item.payload),
            });
        } else {
            if (write_idx != i) {
                queue_[write_idx] = std::move(item);
            }
            ++write_idx;
        }
    }
    queue_.resize(write_idx);
}

LoopbackTransport::LoopbackTransport(LoopbackNetwork& network, PeerId local_id)
    : network_(network), local_id_(local_id) {}

bool LoopbackTransport::send_unreliable(PeerId to_peer, std::span<const u8> payload) {
    network_.send(local_id_, to_peer, payload);
    return true;
}

void LoopbackTransport::poll_packets(std::vector<NetPacket>& out_packets) {
    network_.drain_for_peer(local_id_, out_packets);
}

u32 LoopbackTransport::peer_rtt_ms([[maybe_unused]] PeerId peer) const noexcept {
    return network_.simulated_rtt_ms();
}

}  // namespace wope::net
