#include "wope/net/protocol.hpp"

#include <algorithm>

#include "wope/net/serializer.hpp"

namespace wope::net {

void encode_input_bundle(const InputBundlePacket& pkt, std::vector<u8>& out) {
    out.clear();
    ByteWriter writer(out);
    writer.write_u8(kProtocolVersion);
    writer.write_u8(static_cast<u8>(PacketType::InputBundle));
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
    writer.write_u8(kProtocolVersion);
    writer.write_u8(static_cast<u8>(PacketType::Checksum));
    writer.write_u32(pkt.tick);
    writer.write_u64(pkt.state_hash);
}

PacketType peek_packet_type(std::span<const u8> payload) noexcept {
    if (payload.size() < 2U || payload[0] != kProtocolVersion) {
        return PacketType::Invalid;
    }
    const u8 raw_type = payload[1];
    if (raw_type == static_cast<u8>(PacketType::InputBundle)) {
        return PacketType::InputBundle;
    }
    if (raw_type == static_cast<u8>(PacketType::Checksum)) {
        return PacketType::Checksum;
    }
    return PacketType::Invalid;
}

bool decode_input_bundle(std::span<const u8> payload, InputBundlePacket& out) noexcept {
    if (peek_packet_type(payload) != PacketType::InputBundle) {
        return false;
    }
    ByteReader reader(payload);
    (void)reader.read_u8();  // version
    (void)reader.read_u8();  // type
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
    (void)reader.read_u8();  // version
    (void)reader.read_u8();  // type
    out.tick = reader.read_u32();
    out.state_hash = reader.read_u64();
    return reader.ok() && reader.remaining() == 0U;
}

}  // namespace wope::net
