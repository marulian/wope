#pragma once

/**
 * @file protocol.hpp
 * @brief Compact binary wire protocol for redundant rollback input bundles and desync checksums.
 */

#include <array>
#include <span>
#include <vector>

#include "wope/core/types.hpp"
#include "wope/platform/input_frame.hpp"

namespace wope::net {

inline constexpr u8 kProtocolVersion = 1U;
inline constexpr u32 kMaxRedundantInputs = 8U;

enum class PacketType : u8 {
    Invalid = 0,
    InputBundle = 1,
    Checksum = 2,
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

void encode_input_bundle(const InputBundlePacket& pkt, std::vector<u8>& out);
void encode_checksum(const ChecksumPacket& pkt, std::vector<u8>& out);

[[nodiscard]] PacketType peek_packet_type(std::span<const u8> payload) noexcept;
[[nodiscard]] bool decode_input_bundle(std::span<const u8> payload,
                                       InputBundlePacket& out) noexcept;
[[nodiscard]] bool decode_checksum(std::span<const u8> payload, ChecksumPacket& out) noexcept;

}  // namespace wope::net
