#include "wope/net/protocol.hpp"

#include <algorithm>

#include "wope/net/serializer.hpp"

namespace wope::net {

namespace {

void write_header(ByteWriter& writer, PacketType type) {
    writer.write_u8(kProtocolVersion);
    writer.write_u8(static_cast<u8>(type));
}

void write_room_code(ByteWriter& writer, const std::array<char, 4>& code) {
    for (const char ch : code) {
        writer.write_u8(static_cast<u8>(ch));
    }
}

void read_room_code(ByteReader& reader, std::array<char, 4>& code) noexcept {
    for (char& ch : code) {
        ch = static_cast<char>(reader.read_u8());
    }
}

}  // namespace

void encode_input_bundle(const InputBundlePacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::InputBundle);
    writer.write_u8(static_cast<u8>(pkt.player_index));
    const u8 clamped_count =
        static_cast<u8>(std::min<u32>(pkt.count, kMaxRedundantInputs));
    writer.write_u8(clamped_count);
    writer.write_u32(pkt.newest_tick);
    writer.write_u32(pkt.ack_tick);
    writer.write_i32(pkt.frame_advantage_hint);

    for (u8 i = 0U; i < clamped_count; ++i) {
        const PlayerInputFrame& f = pkt.frames[i];
        writer.write_u16(f.buttons);
        writer.write_i8(f.move_x);
        writer.write_i8(f.move_y);
    }
}

void encode_checksum(const ChecksumPacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::Checksum);
    writer.write_u32(pkt.tick);
    writer.write_u64(pkt.state_hash);
}

void encode_join_request(const JoinRequestPacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::JoinRequest);
    write_room_code(writer, pkt.room_code);
    writer.write_u32(pkt.client_peer);
}

void encode_join_accept(const JoinAcceptPacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::JoinAccept);
    write_room_code(writer, pkt.room_code);
    writer.write_u8(static_cast<u8>(pkt.assigned_slot));
    writer.write_u8(static_cast<u8>(pkt.max_players));
    writer.write_u32(pkt.host_peer);
    writer.write_u8(pkt.occupied_mask);
    writer.write_u8(pkt.ready_mask);
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        writer.write_u32(pkt.roster_peers[i]);
    }
    writer.write_u32(pkt.stage_id);
    writer.write_u32(pkt.mode_flags);
}

void encode_join_reject(const JoinRejectPacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::JoinReject);
    writer.write_u8(pkt.reason);
}

void encode_lobby_state(const LobbyStatePacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::LobbyState);
    write_room_code(writer, pkt.room_code);
    writer.write_u8(static_cast<u8>(pkt.max_players));
    writer.write_u8(pkt.occupied_mask);
    writer.write_u8(pkt.ready_mask);
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        writer.write_u32(pkt.roster_peers[i]);
    }
    writer.write_u32(pkt.stage_id);
    writer.write_u32(pkt.mode_flags);
}

void encode_ready_toggle(const ReadyTogglePacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::ReadyToggle);
    writer.write_u8(static_cast<u8>(pkt.player_slot));
    writer.write_bool(pkt.ready);
}

void encode_start_match(const StartMatchPacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::StartMatch);
    writer.write_u64(pkt.match_seed);
    writer.write_u8(static_cast<u8>(pkt.player_count));
    writer.write_u8(static_cast<u8>(pkt.input_delay));
    writer.write_u8(static_cast<u8>(pkt.max_rollback_frames));
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        writer.write_u32(pkt.player_peers[i]);
    }
    writer.write_u32(pkt.stage_id);
    writer.write_u32(pkt.mode_flags);
}

void encode_heartbeat(const HeartbeatPacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::Heartbeat);
    writer.write_u32(pkt.sender_peer);
}

void encode_leave_room(const LeaveRoomPacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::LeaveRoom);
    writer.write_u8(static_cast<u8>(pkt.player_slot));
}

void encode_return_to_lobby(const ReturnToLobbyPacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::ReturnToLobby);
    writer.write_u32(pkt.stage_id);
    writer.write_u32(pkt.mode_flags);
}

void encode_peer_disconnect(const PeerDisconnectPacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    write_header(writer, PacketType::PeerDisconnect);
    writer.write_u8(static_cast<u8>(pkt.player_slot));
    writer.write_u32(pkt.disconnect_tick);
    writer.write_u8(pkt.ack_mask);
}

PacketType peek_packet_type(std::span<const u8> payload) noexcept {
    if (payload.size() < 2U || payload[0] != kProtocolVersion) {
        return PacketType::Invalid;
    }
    switch (payload[1]) {
        case static_cast<u8>(PacketType::InputBundle):
            return PacketType::InputBundle;
        case static_cast<u8>(PacketType::Checksum):
            return PacketType::Checksum;
        case static_cast<u8>(PacketType::JoinRequest):
            return PacketType::JoinRequest;
        case static_cast<u8>(PacketType::JoinAccept):
            return PacketType::JoinAccept;
        case static_cast<u8>(PacketType::JoinReject):
            return PacketType::JoinReject;
        case static_cast<u8>(PacketType::LobbyState):
            return PacketType::LobbyState;
        case static_cast<u8>(PacketType::ReadyToggle):
            return PacketType::ReadyToggle;
        case static_cast<u8>(PacketType::StartMatch):
            return PacketType::StartMatch;
        case static_cast<u8>(PacketType::Heartbeat):
            return PacketType::Heartbeat;
        case static_cast<u8>(PacketType::LeaveRoom):
            return PacketType::LeaveRoom;
        case static_cast<u8>(PacketType::ReturnToLobby):
            return PacketType::ReturnToLobby;
        case static_cast<u8>(PacketType::PeerDisconnect):
            return PacketType::PeerDisconnect;
        default:
            return PacketType::Invalid;
    }
}

bool decode_input_bundle(std::span<const u8> payload, InputBundlePacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::InputBundle) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    out.player_index = reader.read_u8();
    out.count = reader.read_u8();
    if (out.count > kMaxRedundantInputs) {
        return false;
    }
    out.newest_tick = reader.read_u32();
    out.ack_tick = reader.read_u32();
    out.frame_advantage_hint = reader.read_i32();

    for (u8 i = 0U; i < out.count; ++i) {
        out.frames[i].buttons = reader.read_u16();
        out.frames[i].move_x = reader.read_i8();
        out.frames[i].move_y = reader.read_i8();
    }
    return reader.ok() && reader.remaining() == 0U;
}

bool decode_checksum(std::span<const u8> payload, ChecksumPacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::Checksum) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    out.tick = reader.read_u32();
    out.state_hash = reader.read_u64();
    return reader.ok() && reader.remaining() == 0U;
}

bool decode_join_request(std::span<const u8> payload, JoinRequestPacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::JoinRequest) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    read_room_code(reader, out.room_code);
    out.client_peer = reader.read_u32();
    return reader.ok() && reader.remaining() == 0U;
}

bool decode_join_accept(std::span<const u8> payload, JoinAcceptPacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::JoinAccept) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    read_room_code(reader, out.room_code);
    out.assigned_slot = reader.read_u8();
    out.max_players = reader.read_u8();
    out.host_peer = reader.read_u32();
    out.occupied_mask = reader.read_u8();
    out.ready_mask = reader.read_u8();
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        out.roster_peers[i] = reader.read_u32();
    }
    out.stage_id = reader.read_u32();
    out.mode_flags = reader.read_u32();
    return reader.ok() && reader.remaining() == 0U && out.max_players >= 1U &&
           out.max_players <= kMaxSupportedPlayers && out.assigned_slot < out.max_players;
}

bool decode_join_reject(std::span<const u8> payload, JoinRejectPacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::JoinReject) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    out.reason = reader.read_u8();
    return reader.ok() && reader.remaining() == 0U;
}

bool decode_lobby_state(std::span<const u8> payload, LobbyStatePacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::LobbyState) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    read_room_code(reader, out.room_code);
    out.max_players = reader.read_u8();
    out.occupied_mask = reader.read_u8();
    out.ready_mask = reader.read_u8();
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        out.roster_peers[i] = reader.read_u32();
    }
    out.stage_id = reader.read_u32();
    out.mode_flags = reader.read_u32();
    return reader.ok() && reader.remaining() == 0U && out.max_players >= 1U &&
           out.max_players <= kMaxSupportedPlayers;
}

bool decode_ready_toggle(std::span<const u8> payload, ReadyTogglePacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::ReadyToggle) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    out.player_slot = reader.read_u8();
    out.ready = reader.read_bool();
    return reader.ok() && reader.remaining() == 0U && out.player_slot < kMaxSupportedPlayers;
}

bool decode_start_match(std::span<const u8> payload, StartMatchPacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::StartMatch) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    out.match_seed = reader.read_u64();
    out.player_count = reader.read_u8();
    out.input_delay = reader.read_u8();
    out.max_rollback_frames = reader.read_u8();
    for (u32 i = 0U; i < kMaxSupportedPlayers; ++i) {
        out.player_peers[i] = reader.read_u32();
    }
    out.stage_id = reader.read_u32();
    out.mode_flags = reader.read_u32();
    return reader.ok() && reader.remaining() == 0U && out.player_count >= 1U &&
           out.player_count <= kMaxSupportedPlayers;
}

bool decode_heartbeat(std::span<const u8> payload, HeartbeatPacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::Heartbeat) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    out.sender_peer = reader.read_u32();
    return reader.ok() && reader.remaining() == 0U;
}

bool decode_leave_room(std::span<const u8> payload, LeaveRoomPacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::LeaveRoom) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    out.player_slot = reader.read_u8();
    return reader.ok() && reader.remaining() == 0U && out.player_slot < kMaxSupportedPlayers;
}

bool decode_return_to_lobby(std::span<const u8> payload, ReturnToLobbyPacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::ReturnToLobby) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    out.stage_id = reader.read_u32();
    out.mode_flags = reader.read_u32();
    return reader.ok() && reader.remaining() == 0U;
}

bool decode_peer_disconnect(std::span<const u8> payload, PeerDisconnectPacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::PeerDisconnect) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();
    (void)reader.read_u8();
    out.player_slot = reader.read_u8();
    out.disconnect_tick = reader.read_u32();
    out.ack_mask = reader.read_u8();
    return reader.ok() && reader.remaining() == 0U && out.player_slot < kMaxSupportedPlayers;
}

}  // namespace wope::net
