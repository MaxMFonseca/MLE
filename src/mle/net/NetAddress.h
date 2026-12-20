#pragma once

#include <spdlog/fmt/fmt.h>

#include <array>
#include <compare>
#include <string>

#include "mle/core/Result.h"
#include "mle/utils/Types.h"

namespace mle {
/// A program on a computer. The addresses of IPv4 are written as those of IPv6 that mean the same, so there is only one kind.
struct NetAddress {
    std::array<u8, 16> ip{};
    u16 port = 0;
    u32 scope = 0;  ///< For addresses that only count in one of the networks of this computer: which one

    auto operator<=>(const NetAddress&) const = default;
    [[nodiscard]] bool isIPv4() const;
    /// The same computer, or one in the same home
    [[nodiscard]] bool isNear(const NetAddress& other) const;

    /// What a player types: "192.168.0.7", "192.168.0.7:7777", "[2001:db8::12]:7777" or "play.example.org". `port` counts when there is none in the text.
    /// NOT_FOUND: nobody knows this name. Asking for one takes some milliseconds, or many seconds without a network, so do it in a job. Any thread.
    [[nodiscard]] static Expected<NetAddress> find(const std::string& text, u16 port);
};

/// "192.168.0.7:7777"
[[nodiscard]] std::string toText(const NetAddress& address);
}  // namespace mle

namespace fmt {
template <>
struct formatter<mle::NetAddress> : formatter<std::string> {
    template <typename FormatContext>
    auto format(const mle::NetAddress& v, FormatContext& ctx) const {
        return formatter<std::string>::format(mle::toText(v), ctx);
    }
};
}  // namespace fmt
