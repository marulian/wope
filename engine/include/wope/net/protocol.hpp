#pragma once

/**
 * @file protocol.hpp
 * @brief Compact binary wire protocol for rollback inputs, checksums, and lobby session control.
 */

#include <array>
#include <span>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/net/simulation.hpp"
#include "wope/net/transport.hpp"
#include "wope/platform/input_frame.hpp"

namespace wope::net {

inline constexpr u8 kProtocolVersion = 2U;
inline constexpr u32 kMaxRedundantInputs = 8U;

enum class PacketType : u8 {
    Invalid = 0,
    InputBundle = 1,
    Checksum = 2,
    JoinRequest = 10,
    JoinAccept = 11,
    JoinReject = 12,
    LobbyState = 13,
    ReadyToggle = 14,
    StartMatch = 15,
    Heartbeat = 16,
    LeaveRoom = 17,
    ReturnToLobby = 18,
    PeerDisconnect = 19,
};

struct InputBundlePacket {
    u32 player_index{0U};
    u32 newest_tick{0U};
    u32 ack_tick{0U};
    i32 frame_advantage_hint{0};
    u8 count{0U};
    std::array<PlayerInputFrame, kMaxRedundantInputs> frames{};
};

struct ChecksumPacket {
    u32 tick{0U};
    u64 state_hash{0ULL};
};

struct JoinRequestPacket {
    std::array<char, 4> room_code{'W', 'O', 'P', 'E'};
    PeerId client_peer{kInvalidPeerId};
};

struct JoinAcceptPacket {
    std::array<char, 4> room_code{'W', 'O', 'P', 'E'};
    u32 assigned_slot{0U};
    u32 max_players{kDefaultMaxPlayers};
    PeerId host_peer{kInvalidPeerId};
    std::array<PeerId, kMaxSupportedPlayers> roster_peers{};
    u8 occupied_mask{0U};
    u8 ready_mask{0U};
    u32 stage_id{0U};
    u32 mode_flags{0U};
};

struct JoinRejectPacket {
    u8 reason{0U};
};

struct LobbyStatePacket {
    std::array<char, 4> room_code{'W', 'O', 'P', 'E'};
    u32 max_players{kDefaultMaxPlayers};
    std::array<PeerId, kMaxSupportedPlayers> roster_peers{};
    u8 occupied_mask{0U};
    u8 ready_mask{0U};
    u32 stage_id{0U};
    u32 mode_flags{0U};
};

struct ReadyTogglePacket {
    u32 player_slot{0U};
    bool ready{false};
};

struct StartMatchPacket {
    u64 match_seed{0ULL};
    u32 player_count{kDefaultMaxPlayers};
    u32 input_delay{2U};
    u32 max_rollback_frames{12U};
    std::array<PeerId, kMaxSupportedPlayers> player_peers{};
    u32 stage_id{0U};
    u32 mode_flags{0U};
};

struct HeartbeatPacket {
    PeerId sender_peer{kInvalidPeerId};
};

struct LeaveRoomPacket {
    u32 player_slot{0U};
};

struct ReturnToLobbyPacket {
    u32 stage_id{0U};
    u32 mode_flags{0U};
};

struct PeerDisconnectPacket {
    u32 player_slot{0U};
    u32 disconnect_tick{0U};
    u8 ack_mask{0U};
};

void encode_input_bundle(const InputBundlePacket& pkt, std::vector<u8>& out);
void encode_checksum(const ChecksumPacket& pkt, std::vector<u8>& out);
void encode_join_request(const JoinRequestPacket& pkt, std::vector<u8>& out);
void encode_join_accept(const JoinAcceptPacket& pkt, std::vector<u8>& out);
void encode_join_reject(const JoinRejectPacket& pkt, std::vector<u8>& out);
void encode_lobby_state(const LobbyStatePacket& pkt, std::vector<u8>& out);
void encode_ready_toggle(const ReadyTogglePacket& pkt, std::vector<u8>& out);
void encode_start_match(const StartMatchPacket& pkt, std::vector<u8>& out);
void encode_heartbeat(const HeartbeatPacket& pkt, std::vector<u8>& out);
void encode_leave_room(const LeaveRoomPacket& pkt, std::vector<u8>& out);
void encode_return_to_lobby(const ReturnToLobbyPacket& pkt, std::vector<u8>& out);
void encode_peer_disconnect(const PeerDisconnectPacket& pkt, std::vector<u8>& out);

[[nodiscard]] PacketType peek_packet_type(std::span<const u8> payload) noexcept;
[[nodiscard]] bool decode_input_bundle(std::span<const u8> payload,
                                       InputBundlePacket& out) noexcept;
[[nodiscard]] bool decode_checksum(std::span<const u8> payload, ChecksumPacket& out) noexcept;
[[nodiscard]] bool decode_join_request(std::span<const u8> payload,
                                       JoinRequestPacket& out) noexcept;
[[nodiscard]] bool decode_join_accept(std::span<const u8> payload, JoinAcceptPacket& out) noexcept;
[[nodiscard]] bool decode_join_reject(std::span<const u8> payload, JoinRejectPacket& out) noexcept;
[[nodiscard]] bool decode_lobby_state(std::span<const u8> payload, LobbyStatePacket& out) noexcept;
[[nodiscard]] bool decode_ready_toggle(std::span<const u8> payload,
                                       ReadyTogglePacket& out) noexcept;
[[nodiscard]] bool decode_start_match(std::span<const u8> payload, StartMatchPacket& out) noexcept;
[[nodiscard]] bool decode_heartbeat(std::span<const u8> payload, HeartbeatPacket& out) noexcept;
[[nodiscard]] bool decode_leave_room(std::span<const u8> payload, LeaveRoomPacket& out) noexcept;
[[nodiscard]] bool decode_return_to_lobby(std::span<const u8> payload,
                                          ReturnToLobbyPacket& out) noexcept;
[[nodiscard]] bool decode_peer_disconnect(std::span<const u8> payload,
                                          PeerDisconnectPacket& out) noexcept;

}  // namespace wope::net
