#include "wope/net/udp_transport.hpp"

#include <array>
#include <cstring>
#include <unordered_map>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <mswsock.h>
#include <ws2tcpip.h>
#elif !defined(__EMSCRIPTEN__)
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace wope::net {

#if defined(_WIN32)
using SocketHandle = SOCKET;
inline constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
#elif !defined(__EMSCRIPTEN__)
using SocketHandle = int;
inline constexpr SocketHandle kInvalidSocket = -1;
#endif

struct UdpTransport::Impl {
#if !defined(__EMSCRIPTEN__)
    SocketHandle sock{kInvalidSocket};
    u16 bound_port{0U};
    std::unordered_map<PeerId, sockaddr_in> peers{};
    bool relay_enabled{false};
    sockaddr_in relay_addr{};
#if defined(_WIN32)
    bool wsa_initialized{false};
#endif
#endif

    [[nodiscard]] PeerId find_peer_by_addr([[maybe_unused]] const void* addr_ptr) const noexcept {
#if !defined(__EMSCRIPTEN__)
        const auto* addr = static_cast<const sockaddr_in*>(addr_ptr);
        for (const auto& [id, ep] : peers) {
            if (ep.sin_addr.s_addr == addr->sin_addr.s_addr && ep.sin_port == addr->sin_port) {
                return id;
            }
        }
#endif
        return kInvalidPeerId;
    }
};

UdpTransport::UdpTransport(PeerId local_id)
    : impl_(std::make_unique<Impl>()), local_id_(local_id) {}

UdpTransport::~UdpTransport() {
    close();
}

bool UdpTransport::bind(u16 port) {
#if defined(__EMSCRIPTEN__)
    (void)port;
    return false;
#else
    close();

#if defined(_WIN32)
    WSADATA wsa_data{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        return false;
    }
    impl_->wsa_initialized = true;
#endif

    impl_->sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (impl_->sock == kInvalidSocket) {
        close();
        return false;
    }

#if defined(_WIN32)
    u_long non_blocking = 1UL;
    if (ioctlsocket(impl_->sock, FIONBIO, &non_blocking) != 0) {
        close();
        return false;
    }
    BOOL new_behavior = FALSE;
    DWORD bytes_returned = 0;
    (void)WSAIoctl(impl_->sock, SIO_UDP_CONNRESET, &new_behavior, sizeof(new_behavior), nullptr, 0,
                   &bytes_returned, nullptr, nullptr);
#else
    const int flags = fcntl(impl_->sock, F_GETFL, 0);
    if (flags < 0 || fcntl(impl_->sock, F_SETFL, flags | O_NONBLOCK) < 0) {
        close();
        return false;
    }
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (::bind(impl_->sock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        close();
        return false;
    }

    sockaddr_in actual{};
#if defined(_WIN32)
    int len = static_cast<int>(sizeof(actual));
#else
    socklen_t len = sizeof(actual);
#endif
    if (getsockname(impl_->sock, reinterpret_cast<sockaddr*>(&actual), &len) == 0) {
        impl_->bound_port = ntohs(actual.sin_port);
    }
    return true;
#endif
}

void UdpTransport::close() {
#if !defined(__EMSCRIPTEN__)
    if (impl_ == nullptr) {
        return;
    }
    if (impl_->sock != kInvalidSocket) {
#if defined(_WIN32)
        closesocket(impl_->sock);
#else
        ::close(impl_->sock);
#endif
        impl_->sock = kInvalidSocket;
    }
    impl_->bound_port = 0U;
#if defined(_WIN32)
    if (impl_->wsa_initialized) {
        WSACleanup();
        impl_->wsa_initialized = false;
    }
#endif
#endif
}

bool UdpTransport::is_bound() const noexcept {
#if defined(__EMSCRIPTEN__)
    return false;
#else
    return impl_ != nullptr && impl_->sock != kInvalidSocket;
#endif
}

u16 UdpTransport::bound_port() const noexcept {
#if defined(__EMSCRIPTEN__)
    return 0U;
#else
    return impl_ != nullptr ? impl_->bound_port : 0U;
#endif
}

bool UdpTransport::register_peer(const PeerEndpoint& endpoint) {
#if defined(__EMSCRIPTEN__)
    (void)endpoint;
    return false;
#else
    if (impl_ == nullptr || endpoint.peer_id == kInvalidPeerId) {
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(endpoint.port);
    if (inet_pton(AF_INET, endpoint.host.c_str(), &addr.sin_addr) != 1) {
        return false;
    }
    impl_->peers[endpoint.peer_id] = addr;
    return true;
#endif
}

void UdpTransport::remove_peer(PeerId peer_id) {
#if defined(__EMSCRIPTEN__)
    (void)peer_id;
#else
    if (impl_ != nullptr) {
        impl_->peers.erase(peer_id);
    }
#endif
}

bool UdpTransport::set_relay_server(const std::string& host, u16 port) {
#if defined(__EMSCRIPTEN__)
    (void)host;
    (void)port;
    return false;
#else
    if (impl_ == nullptr || port == 0U) {
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        return false;
    }
    impl_->relay_addr = addr;
    impl_->relay_enabled = true;
    return true;
#endif
}

void UdpTransport::clear_relay_server() {
#if !defined(__EMSCRIPTEN__)
    if (impl_ != nullptr) {
        impl_->relay_enabled = false;
        impl_->relay_addr = {};
    }
#endif
}

bool UdpTransport::send_unreliable(PeerId to_peer, std::span<const u8> payload) {
#if defined(__EMSCRIPTEN__)
    (void)to_peer;
    (void)payload;
    return false;
#else
    if (!is_bound() || payload.empty() || payload.size() > 2036U) {
        return false;
    }
    const auto it = impl_->peers.find(to_peer);
    if (it != impl_->peers.end()) {
        const auto sent = sendto(impl_->sock, reinterpret_cast<const char*>(payload.data()),
                                 static_cast<int>(payload.size()), 0,
                                 reinterpret_cast<const sockaddr*>(&it->second),
                                 static_cast<int>(sizeof(sockaddr_in)));
        return sent == static_cast<decltype(sent)>(payload.size());
    }
    if (impl_->relay_enabled && to_peer != kInvalidPeerId) {
        std::array<u8, 2048> framed{};
        framed[0] = static_cast<u8>('W');
        framed[1] = static_cast<u8>('R');
        framed[2] = static_cast<u8>('L');
        framed[3] = static_cast<u8>('Y');
        for (u32 b = 0U; b < 4U; ++b) {
            framed[4U + b] = static_cast<u8>((local_id_ >> (b * 8U)) & 0xFFU);
            framed[8U + b] = static_cast<u8>((to_peer >> (b * 8U)) & 0xFFU);
        }
        std::memcpy(framed.data() + 12U, payload.data(), payload.size());
        const usize total_size = 12U + payload.size();
        const auto sent = sendto(impl_->sock, reinterpret_cast<const char*>(framed.data()),
                                 static_cast<int>(total_size), 0,
                                 reinterpret_cast<const sockaddr*>(&impl_->relay_addr),
                                 static_cast<int>(sizeof(sockaddr_in)));
        return sent == static_cast<decltype(sent)>(total_size);
    }
    return false;
#endif
}

void UdpTransport::poll_packets(std::vector<NetPacket>& out_packets) {
#if defined(__EMSCRIPTEN__)
    (void)out_packets;
#else
    if (!is_bound()) {
        return;
    }
    std::array<u8, 2048> buffer{};
    for (;;) {
        sockaddr_in from_addr{};
#if defined(_WIN32)
        int from_len = static_cast<int>(sizeof(from_addr));
#else
        socklen_t from_len = sizeof(from_addr);
#endif
        const auto received =
            recvfrom(impl_->sock, reinterpret_cast<char*>(buffer.data()),
                     static_cast<int>(buffer.size()), 0,
                     reinterpret_cast<sockaddr*>(&from_addr), &from_len);
        if (received < 0) {
#if defined(_WIN32)
            if (WSAGetLastError() == WSAECONNRESET) {
                continue;
            }
#else
            if (errno == EINTR) {
                continue;
            }
#endif
            break;
        }
        if (received == 0) {
            continue;
        }

        const bool from_relay =
            impl_->relay_enabled &&
            from_addr.sin_addr.s_addr == impl_->relay_addr.sin_addr.s_addr &&
            from_addr.sin_port == impl_->relay_addr.sin_port && received >= 12 &&
            buffer[0] == static_cast<u8>('W') && buffer[1] == static_cast<u8>('R') &&
            buffer[2] == static_cast<u8>('L') && buffer[3] == static_cast<u8>('Y');

        if (from_relay) {
            const PeerId from_peer = static_cast<PeerId>(buffer[4]) |
                                     (static_cast<PeerId>(buffer[5]) << 8U) |
                                     (static_cast<PeerId>(buffer[6]) << 16U) |
                                     (static_cast<PeerId>(buffer[7]) << 24U);
            if (from_peer == kInvalidPeerId) {
                continue;
            }
            out_packets.push_back(NetPacket{
                .from_peer = from_peer,
                .payload = std::vector<u8>(buffer.begin() + 12,
                                           buffer.begin() + static_cast<usize>(received)),
            });
            continue;
        }

        const PeerId from_peer = impl_->find_peer_by_addr(&from_addr);
        if (from_peer == kInvalidPeerId) {
            continue;
        }
        out_packets.push_back(NetPacket{
            .from_peer = from_peer,
            .payload = std::vector<u8>(buffer.begin(),
                                       buffer.begin() + static_cast<usize>(received)),
        });
    }
#endif
}

u32 UdpTransport::peer_rtt_ms([[maybe_unused]] PeerId peer) const noexcept {
    return 0U;
}

}  // namespace wope::net
