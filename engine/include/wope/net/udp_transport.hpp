#pragma once

/**
 * @file udp_transport.hpp
 * @brief Native non-blocking UDP INetworkTransport (WinSock2 / POSIX / console-compatible).
 */

#include <memory>
#include <string>

#include "wope/core/types.hpp"
#include "wope/net/transport.hpp"

namespace wope::net {

struct PeerEndpoint {
    PeerId peer_id{kInvalidPeerId};
    std::string host{"127.0.0.1"};
    u16 port{0U};
};

class UdpTransport final : public INetworkTransport {
public:
    explicit UdpTransport(PeerId local_id);
    ~UdpTransport() override;

    bool bind(u16 port = 0U);
    void close();
    [[nodiscard]] bool is_bound() const noexcept;
    [[nodiscard]] u16 bound_port() const noexcept;

    bool register_peer(const PeerEndpoint& endpoint);
    void remove_peer(PeerId peer_id);
    bool set_relay_server(const std::string& host, u16 port);
    void clear_relay_server();

    [[nodiscard]] PeerId local_peer_id() const noexcept override { return local_id_; }
    bool send_unreliable(PeerId to_peer, std::span<const u8> payload) override;
    void poll_packets(std::vector<NetPacket>& out_packets) override;
    [[nodiscard]] u32 peer_rtt_ms(PeerId peer) const noexcept override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_{};
    PeerId local_id_{kInvalidPeerId};
};

}  // namespace wope::net
