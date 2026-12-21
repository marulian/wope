#include "wope/net/web_transport.hpp"

#include <array>
#include <cstdlib>
#include <string>
#include <utility>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace wope::net {

namespace {

#ifdef __EMSCRIPTEN__
EM_JS(int, wope_webnet_send, (unsigned int to_peer, const unsigned char* ptr, unsigned int len), {
    if (typeof window === 'undefined' || !window.WopeNet ||
        typeof window.WopeNet.sendPacket !== 'function') {
        return 0;
    }
    const copy = len > 0 ? HEAPU8.slice(ptr, ptr + len) : new Uint8Array(0);
    return window.WopeNet.sendPacket(to_peer >>> 0, copy) ? 1 : 0;
});

EM_JS(int, wope_webnet_pop_packet,
      (unsigned int* out_from_peer, unsigned char* dst, unsigned int cap), {
    if (typeof window === 'undefined' || !window.WopeNet ||
        !Array.isArray(window.WopeNet.rxQueue) || window.WopeNet.rxQueue.length === 0) {
        return -1;
    }
    const item = window.WopeNet.rxQueue.shift();
    if (!item || !item.bytes) {
        return -1;
    }
    const bytes = item.bytes instanceof Uint8Array ? item.bytes : new Uint8Array(item.bytes);
    if (bytes.length > cap) {
        return -1;
    }
    HEAPU32[out_from_peer >> 2] = (item.fromPeer >>> 0);
    if (bytes.length > 0) {
        HEAPU8.set(bytes, dst);
    }
    return bytes.length | 0;
});

EM_JS(unsigned int, wope_webnet_peer_rtt, (unsigned int peer), {
    if (typeof window === 'undefined' || !window.WopeNet ||
        typeof window.WopeNet.getPeerRtt !== 'function') {
        return 0;
    }
    return (window.WopeNet.getPeerRtt(peer >>> 0) >>> 0);
});

EM_JS(int, wope_webnet_pop_command, (char* dst, unsigned int cap), {
    if (typeof window === 'undefined' || !window.WopeNet ||
        !Array.isArray(window.WopeNet.cmdQueue) || window.WopeNet.cmdQueue.length === 0) {
        return -1;
    }
    const line = String(window.WopeNet.cmdQueue.shift() || '');
    const written = stringToUTF8(line, dst, cap);
    return written | 0;
});

EM_JS(void, wope_webnet_publish_status, (const char* ptr, unsigned int len), {
    if (typeof window === 'undefined' || !window.WopeNet ||
        typeof window.WopeNet.onWasmStatus !== 'function') {
        return;
    }
    window.WopeNet.onWasmStatus(UTF8ToString(ptr, len));
});
#endif

[[nodiscard]] u32 parse_u32_field(std::string_view sv, u32 fallback) noexcept {
    if (sv.empty()) {
        return fallback;
    }
    std::string tmp{sv};
    char* end_ptr = nullptr;
    const unsigned long val = std::strtoul(tmp.c_str(), &end_ptr, 10);
    if (end_ptr == tmp.c_str()) {
        return fallback;
    }
    return static_cast<u32>(val);
}

[[nodiscard]] std::array<std::string_view, 6> split_pipe_fields(std::string_view line) noexcept {
    std::array<std::string_view, 6> fields{};
    usize start = 0U;
    for (usize i = 0U; i < fields.size(); ++i) {
        if (start > line.size()) {
            break;
        }
        const usize sep = line.find('|', start);
        if (sep == std::string_view::npos || i + 1U == fields.size()) {
            fields[i] = line.substr(start);
            break;
        }
        fields[i] = line.substr(start, sep - start);
        start = sep + 1U;
    }
    return fields;
}

}  // namespace

WebTransport::WebTransport(PeerId local_id) : local_id_(local_id) {}

WebNetCommand WebTransport::parse_command_line(std::string_view line) {
    WebNetCommand cmd{};
    if (line.empty()) {
        return cmd;
    }

    const auto f = split_pipe_fields(line);
    if (f[0] == "HOST") {
        cmd.type = WebNetCommandType::HostRoom;
    } else if (f[0] == "JOIN") {
        cmd.type = WebNetCommandType::JoinRoom;
    } else if (f[0] == "READY") {
        cmd.type = WebNetCommandType::SetReady;
    } else if (f[0] == "START") {
        cmd.type = WebNetCommandType::StartMatch;
    } else if (f[0] == "LEAVE") {
        cmd.type = WebNetCommandType::LeaveRoom;
    } else if (f[0] == "STAGE" || f[0] == "CIRCUIT") {
        cmd.type = WebNetCommandType::SelectStage;
    } else if (f[0] == "REMATCH" || f[0] == "LOBBY") {
        cmd.type = WebNetCommandType::ReturnToLobby;
    } else {
        return cmd;
    }

    cmd.local_peer = parse_u32_field(f[1], kInvalidPeerId);
    cmd.host_peer = parse_u32_field(f[2], kInvalidPeerId);
    cmd.room_code = std::string{f[3]};
    cmd.arg_u32 = parse_u32_field(f[4], 0U);
    cmd.arg_bool = (!f[5].empty() && (f[5] == "1" || f[5] == "true" || f[5] == "TRUE"));
    return cmd;
}

bool WebTransport::send_unreliable(PeerId to_peer, std::span<const u8> payload) {
#ifdef __EMSCRIPTEN__
    const unsigned char* data = payload.empty() ? nullptr : payload.data();
    return wope_webnet_send(to_peer, data, static_cast<unsigned int>(payload.size())) != 0;
#else
    (void)to_peer;
    (void)payload;
    return false;
#endif
}

void WebTransport::poll_packets(std::vector<NetPacket>& out_packets) {
#ifdef __EMSCRIPTEN__
    constexpr unsigned int kMaxPacketBytes = 4096U;
    std::array<unsigned char, kMaxPacketBytes> scratch{};
    for (u32 iter = 0U; iter < 128U; ++iter) {
        unsigned int from_peer = kInvalidPeerId;
        const int len = wope_webnet_pop_packet(&from_peer, scratch.data(), kMaxPacketBytes);
        if (len < 0) {
            break;
        }
        NetPacket pkt{};
        pkt.from_peer = static_cast<PeerId>(from_peer);
        pkt.payload.assign(scratch.begin(), scratch.begin() + len);
        out_packets.push_back(std::move(pkt));
    }
#else
    for (auto& pkt : native_rx_) {
        out_packets.push_back(std::move(pkt));
    }
    native_rx_.clear();
#endif
}

u32 WebTransport::peer_rtt_ms(PeerId peer) const noexcept {
#ifdef __EMSCRIPTEN__
    return static_cast<u32>(wope_webnet_peer_rtt(peer));
#else
    const auto it = native_rtts_.find(peer);
    return it != native_rtts_.end() ? it->second : 0U;
#endif
}

void WebTransport::poll_ui_commands(std::vector<WebNetCommand>& out_commands) {
#ifdef __EMSCRIPTEN__
    constexpr unsigned int kMaxCmdBytes = 512U;
    std::array<char, kMaxCmdBytes> buf{};
    for (u32 iter = 0U; iter < 32U; ++iter) {
        const int len = wope_webnet_pop_command(buf.data(), kMaxCmdBytes);
        if (len < 0) {
            break;
        }
        const auto parsed = parse_command_line(std::string_view{buf.data()});
        if (parsed.type != WebNetCommandType::None) {
            out_commands.push_back(parsed);
        }
    }
#else
    for (auto& cmd : native_cmds_) {
        out_commands.push_back(std::move(cmd));
    }
    native_cmds_.clear();
#endif
}

void WebTransport::publish_status_json(std::string_view status_json) {
#ifdef __EMSCRIPTEN__
    if (!status_json.empty()) {
        wope_webnet_publish_status(status_json.data(), static_cast<unsigned int>(status_json.size()));
    }
#else
    (void)status_json;
#endif
}

void WebTransport::inject_incoming_packet(PeerId from_peer, std::span<const u8> payload) {
    NetPacket pkt{};
    pkt.from_peer = from_peer;
    pkt.payload.assign(payload.begin(), payload.end());
    native_rx_.push_back(std::move(pkt));
}

void WebTransport::inject_ui_command(WebNetCommand cmd) {
    native_cmds_.push_back(std::move(cmd));
}

void WebTransport::set_peer_rtt_ms(PeerId peer, u32 rtt_ms) {
    native_rtts_[peer] = rtt_ms;
}

}  // namespace wope::net
