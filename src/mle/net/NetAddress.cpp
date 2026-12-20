#include "NetAddress.h"

#include <algorithm>
#include <optional>
#include <span>

#include "Sockets.h"
#include "mle/utils/String.h"

#ifndef _WIN32
#include <arpa/inet.h>
#endif

namespace mle {
namespace {
constexpr std::array<u8, 12> IPV4{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};  // ::ffff:192.168.0.7
}  // namespace

Expected<NetAddress> NetAddress::find(const std::string& text, u16 port) {
    std::string host{trim(text)};
    std::string number;
    const auto colon = host.rfind(':');
    const bool is_ipv6 = colon != std::string::npos && host.find(':') != colon;
    if (host.starts_with('[')) {
        const auto end = host.find(']');
        if (end == std::string::npos || (end + 1 < host.size() && host[end + 1] != ':')) {
            return std::unexpected(Result::PARSE_ERROR);
        }
        number = end + 1 < host.size() ? host.substr(end + 2) : fmt::to_string(port);
        host = host.substr(1, end - 1);
    } else if (colon != std::string::npos && !is_ipv6) {
        number = host.substr(colon + 1);
        host.resize(colon);
    } else {
        number = fmt::to_string(port);
    }
    const auto port_r = strTo<u16>(number);
    if (host.empty() || !port_r.has_value() || *port_r == 0) {
        return std::unexpected(Result::PARSE_ERROR);
    }
    net::startSockets();
    addrinfo wanted{};
    wanted.ai_flags = AI_V4MAPPED | AI_ALL;
    wanted.ai_family = AF_INET6;
    wanted.ai_socktype = SOCK_DGRAM;
    addrinfo* found = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &wanted, &found) != 0 || found == nullptr) {
        return std::unexpected(Result::NOT_FOUND);
    }
    // A name may have several. Every computer can reach the ones of IPv4.
    std::optional<NetAddress> ret;
    for (const addrinfo* one = found; one != nullptr && !(ret && ret->isIPv4()); one = one->ai_next) {
        sockaddr_in6 address{};
        std::memcpy(&address, one->ai_addr, std::min(sizeof(address), as<usize>(one->ai_addrlen)));
        if (const NetAddress next = net::fromSystem(address); !ret || next.isIPv4()) {
            ret = next;
        }
    }
    freeaddrinfo(found);
    ret->port = *port_r;
    return *ret;
}

bool NetAddress::isNear(const NetAddress& other) const {
    const usize part = isIPv4() || other.isIPv4() ? ip.size() : ip.size() / 2;  // With IPv6, a home has the second half for itself.
    return std::ranges::equal(std::span{ip}.first(part), std::span{other.ip}.first(part));
}

bool NetAddress::isIPv4() const {
    return std::ranges::equal(IPV4, std::span{ip}.first(IPV4.size()));
}

std::string toText(const NetAddress& address) {
    if (address.isIPv4()) {
        return fmt::format("{}.{}.{}.{}:{}", address.ip[12], address.ip[13], address.ip[14], address.ip[15], address.port);
    }
    std::array<char, INET6_ADDRSTRLEN> text{};
    inet_ntop(AF_INET6, address.ip.data(), text.data(), text.size());
    return fmt::format("[{}]:{}", text.data(), address.port);
}
}  // namespace mle
