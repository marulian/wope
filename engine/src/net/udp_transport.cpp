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
#include <ws2tcpip.h>
#elif !defined(__EMSCRIPTEN__)
#include <arpa/inet.h>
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

void UdpTransport::register_peer(const PeerEndpoint& endpoint) {
#if defined(__EMSCRIPTEN__)
    (void)endpoint;
#else
    if (impl_ == nullptr || endpoint.peer_id == kInvalidPeerId) {
        return;
    }
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(endpoint.port);
    if (inet_pton(AF_INET, endpoint.host.c_str(), &addr.sin_addr) == 1) {
        impl_->peers[endpoint.peer_id] = addr;
    }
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

bool UdpTransport::send_unreliable(PeerId to_peer, std::span<const u8> payload) {
#if defined(__EMSCRIPTEN__)
    (void)to_peer;
    (void)payload;
    return false;
#else
    if (!is_bound() || payload.empty()) {
        return false;
    }
    const auto it = impl_->peers.find(to_peer);
    if (it == impl_->peers.end()) {
        return false;
    }
    const auto sent = sendto(impl_->sock, reinterpret_cast<const char*>(payload.data()),
                             static_cast<int>(payload.size()), 0,
                             reinterpret_cast<const sockaddr*>(&it->second),
                             static_cast<int>(sizeof(sockaddr_in)));
    return sent == static_cast<decltype(sent)>(payload.size());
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
        if (received <= 0) {
            break;
        }
        const PeerId from_peer = impl_->find_peer_by_addr(&from_addr);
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
