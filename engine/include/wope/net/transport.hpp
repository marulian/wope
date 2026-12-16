#pragma once

/**
 * @file transport.hpp
 * @brief Platform- and console-agnostic datagram network transport interface.
 */

#include <span>
#include <vector>

#include "wope/core/types.hpp"

namespace wope::net {

using PeerId = u32;
inline constexpr PeerId kInvalidPeerId = 0xFFFFFFFFU;

struct NetPacket {
    PeerId from_peer{kInvalidPeerId};
    std::vector<u8> payload{};
};

/// Abstract unreliable datagram transport for desktop, WebRTC/WebSocket, and console SDKs.
class INetworkTransport {
public:
    virtual ~INetworkTransport() = default;

    [[nodiscard]] virtual PeerId local_peer_id() const noexcept = 0;
    virtual bool send_unreliable(PeerId to_peer, std::span<const u8> payload) = 0;
    virtual void poll_packets(std::vector<NetPacket>& out_packets) = 0;
    [[nodiscard]] virtual u32 peer_rtt_ms(PeerId peer) const noexcept = 0;
};

}  // namespace wope::net
