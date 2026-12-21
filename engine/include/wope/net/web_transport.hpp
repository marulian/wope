#pragma once

/**
 * @file web_transport.hpp
 * @brief Browser WebRTC/WebSocket/BroadcastChannel datagram transport bridge for Emscripten.
 */

#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/net/transport.hpp"

namespace wope::net {

enum class WebNetCommandType : u8 {
    None = 0,
    HostRoom = 1,
    JoinRoom = 2,
    SetReady = 3,
    StartMatch = 4,
    LeaveRoom = 5,
    SelectStage = 6,
    ReturnToLobby = 7
};

struct WebNetCommand {
    WebNetCommandType type{WebNetCommandType::None};
    PeerId local_peer{kInvalidPeerId};
    PeerId host_peer{kInvalidPeerId};
    u32 arg_u32{0U};
    bool arg_bool{false};
    std::string room_code{};
};

/// Hybrid browser transport backed by window.WopeNet on Emscripten and in-memory queues natively.
class WebTransport final : public INetworkTransport {
public:
    explicit WebTransport(PeerId local_id = 1U);

    void set_local_peer_id(PeerId id) noexcept { local_id_ = id; }
    [[nodiscard]] PeerId local_peer_id() const noexcept override { return local_id_; }

    bool send_unreliable(PeerId to_peer, std::span<const u8> payload) override;
    void poll_packets(std::vector<NetPacket>& out_packets) override;
    [[nodiscard]] u32 peer_rtt_ms(PeerId peer) const noexcept override;

    void poll_ui_commands(std::vector<WebNetCommand>& out_commands);
    void publish_status_json(std::string_view status_json);

    // Native & unit-test helpers.
    void inject_incoming_packet(PeerId from_peer, std::span<const u8> payload);
    void inject_ui_command(WebNetCommand cmd);
    void set_peer_rtt_ms(PeerId peer, u32 rtt_ms);

    [[nodiscard]] static WebNetCommand parse_command_line(std::string_view line);

private:
    PeerId local_id_{1U};
    std::vector<NetPacket> native_rx_{};
    std::vector<WebNetCommand> native_cmds_{};
    std::unordered_map<PeerId, u32> native_rtts_{};
};

}  // namespace wope::net
