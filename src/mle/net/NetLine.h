#pragma once

#include <chrono>
#include <span>

#include "NetAddress.h"

namespace mle {
using NetClock = std::chrono::steady_clock;
using NetTime = NetClock::time_point;

/// Carries packets from one address to another. They may get lost, come twice or in another order. One thread at a time.
class NetLine {
  public:
    MLE_NO_COPY_MOVE(NetLine)

    /// What every network carries in one piece
    static constexpr usize MAX_PACKET = 1200;

    NetLine() = default;
    virtual ~NetLine() = default;

    /// Never waits. When it does not work, the packet is lost.
    virtual void send(const NetAddress& to, std::span<const u8> packet) = 0;
    /// The next one that has arrived, or false when there is none.
    virtual bool receive(NetAddress& from, Bytes& packet) = 0;
    /// Once in every turn, before anything else
    virtual void update([[maybe_unused]] NetTime now) {}
};
}  // namespace mle
