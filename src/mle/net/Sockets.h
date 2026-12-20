#pragma once

// The sockets of the system. Only for cpp files.
#include <bit>
#include <cstring>

#include "NetAddress.h"
#include "mle/utils/Utils.h"

#ifdef _WIN32
#include "mle/utils/Windows.h"  // First, because the others include windows.h as it is.
// After that
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace mle::net {
/// Windows wants to hear of it before the first use.
void startSockets();

[[nodiscard]] inline sockaddr_in6 toSystem(const NetAddress& address) {
    sockaddr_in6 ret{};
    ret.sin6_family = AF_INET6;
    ret.sin6_port = htons(address.port);
    ret.sin6_scope_id = address.scope;
    std::memcpy(&ret.sin6_addr, address.ip.data(), address.ip.size());
    return ret;
}
[[nodiscard]] inline NetAddress fromSystem(const sockaddr_in6& address) {
    NetAddress ret{.port = ntohs(address.sin6_port), .scope = address.sin6_scope_id};
    std::memcpy(ret.ip.data(), &address.sin6_addr, ret.ip.size());
    return ret;
}
}  // namespace mle::net
