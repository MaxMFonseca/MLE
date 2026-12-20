#include "UdpLine.h"

#include <algorithm>
#include <array>
#include <string>

#include "Sockets.h"
#include "mle/core/Logger.h"

#ifdef _WIN32
#include <mstcpip.h>
#include <mswsock.h>
#else
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#endif

namespace mle {
namespace {
constexpr int BUFFER = 1'048'576;  // Bytes. A program that does not listen for a moment, because it loads something, loses nothing.

#ifdef _WIN32
using Handle = SOCKET;
constexpr Handle NONE = INVALID_SOCKET;
int lastError() {
    return WSAGetLastError();
}
bool isEmpty(int error) {
    return error == WSAEWOULDBLOCK;
}
void closeSocket(Handle socket) {
    closesocket(socket);
}
bool neverWait(Handle socket) {
    // Otherwise a packet to a program that is gone makes the next recvfrom() fail.
    BOOL off = FALSE;
    DWORD size = 0;
    WSAIoctl(socket, SIO_UDP_CONNRESET, &off, sizeof(off), nullptr, 0, &size, nullptr, nullptr);
    u_long on = 1;
    return ioctlsocket(socket, FIONBIO, &on) == 0;
}
#else
using Handle = int;
constexpr Handle NONE = -1;
int lastError() {
    return errno;
}
bool isEmpty(int error) {
    return error == EAGAIN || error == EWOULDBLOCK;
}
void closeSocket(Handle socket) {
    close(socket);
}
bool neverWait(Handle socket) {
    return fcntl(socket, F_SETFL, O_NONBLOCK) == 0 && fcntl(socket, F_SETFD, FD_CLOEXEC) == 0;
}
#endif

template <typename T>
bool set(Handle socket, int level, int name, const T& value) {
    return setsockopt(socket, level, name, rAs<const char*>(&value), sizeof(value)) == 0;
}
sockaddr_in toIPv4(const NetAddress& address) {
    sockaddr_in ret{};
    ret.sin_family = AF_INET;
    ret.sin_port = htons(address.port);
    std::memcpy(&ret.sin_addr, address.ip.data() + 12, 4);
    return ret;
}
/// The system has written one of IPv4 into this place.
NetAddress fromIPv4(const sockaddr_in6& place) {
    sockaddr_in address{};
    std::memcpy(&address, &place, sizeof(address));
    NetAddress ret{.port = ntohs(address.sin_port)};
    ret.ip[10] = ret.ip[11] = 0xFF;
    std::memcpy(ret.ip.data() + 12, &address.sin_addr, 4);
    return ret;
}
}  // namespace

void net::startSockets() {
#ifdef _WIN32
    [[maybe_unused]] static const int started = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data);
    }();
#endif
}

Expected<std::unique_ptr<UdpLine>> UdpLine::open(u16 port) {
    net::startSockets();
    const auto fail = [&](Handle socket) {
        MLE_E("Could not open port {}: {}", port, std::system_category().message(lastError()));
        if (socket != NONE) {
            closeSocket(socket);
        }
        return std::unexpected(Result::FAILED_TO_OPEN);
    };
    std::unique_ptr<UdpLine> ret{new UdpLine()};
    Handle socket = ::socket(AF_INET6, SOCK_DGRAM, 0);
    ret->only_ipv4_ = socket == NONE || !set(socket, IPPROTO_IPV6, IPV6_V6ONLY, 0);  // Some have switched IPv6 off.
    if (ret->only_ipv4_) {
        if (socket != NONE) {
            closeSocket(socket);
        }
        socket = ::socket(AF_INET, SOCK_DGRAM, 0);
    }
    if (socket == NONE || !neverWait(socket)) {
        return fail(socket);
    }
    set(socket, SOL_SOCKET, SO_RCVBUF, BUFFER);
    set(socket, SOL_SOCKET, SO_SNDBUF, BUFFER);

    const sockaddr_in any_ipv4 = toIPv4({.port = port});
    const sockaddr_in6 any = net::toSystem({.port = port});
    const auto* const address = ret->only_ipv4_ ? rAs<const sockaddr*>(&any_ipv4) : rAs<const sockaddr*>(&any);
    sockaddr_in6 mine{};
    socklen_t size = sizeof(mine);
    if (bind(socket, address, ret->only_ipv4_ ? sizeof(any_ipv4) : sizeof(any)) != 0 || getsockname(socket, rAs<sockaddr*>(&mine), &size) != 0) {
        return fail(socket);
    }
    ret->socket_ = as<u64>(socket);
    ret->port_ = ntohs(mine.sin6_port);  // At the same place in both kinds
    return ret;
}

UdpLine::~UdpLine() {
    if (port_ != 0) {
        closeSocket(as<Handle>(socket_));
    }
}

void UdpLine::send(const NetAddress& to, std::span<const u8> packet) {
    if (only_ipv4_ && !to.isIPv4()) {
        return;
    }
    const auto ipv4 = toIPv4(to);
    const auto ipv6 = net::toSystem(to);
    const auto* const address = only_ipv4_ ? rAs<const sockaddr*>(&ipv4) : rAs<const sockaddr*>(&ipv6);
    // A full buffer, a cable that is out: all the same as a packet that gets lost on its way.
    (void)sendto(as<Handle>(socket_), rAs<const char*>(packet.data()), packet.size(), 0, address, only_ipv4_ ? sizeof(ipv4) : sizeof(ipv6));
}

bool UdpLine::receive(NetAddress& from, Bytes& packet) {
    std::array<u8, MAX_PACKET + 1> buffer{};
    for (int i = 0; i < 10'000; ++i) {  // Some mistakes are about a packet that we have sent, and the next one may be fine.
        sockaddr_in6 address{};
        socklen_t size = sizeof(address);
        const auto got = recvfrom(as<Handle>(socket_), rAs<char*>(buffer.data()), buffer.size(), 0, rAs<sockaddr*>(&address), &size);
        if (got < 0 && isEmpty(lastError())) {
            return false;
        }
        if (got < 0 || as<usize>(got) > MAX_PACKET) {  // Nobody of us sends such long ones.
            continue;
        }
        from = only_ipv4_ ? fromIPv4(address) : net::fromSystem(address);
        packet.assign(buffer.begin(), buffer.begin() + got);
        return true;
    }
    return false;
}
}  // namespace mle
