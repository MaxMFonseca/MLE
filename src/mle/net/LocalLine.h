#pragma once

#include <memory>
#include <utility>

#include "NetLine.h"

namespace mle {
/// Between a client and a server in the same program, so a single player needs no network. Addresses do not matter, there are only two ends.
class LocalLine final : public NetLine {
  public:
    using Ends = std::pair<std::unique_ptr<LocalLine>, std::unique_ptr<LocalLine>>;

    /// Each of them may belong to another thread, and one may go before the other.
    [[nodiscard]] static Ends pair();

    void send(const NetAddress& to, std::span<const u8> packet) override;
    bool receive(NetAddress& from, Bytes& packet) override;

  private:
    struct Wire;

    std::shared_ptr<Wire> in_;
    std::shared_ptr<Wire> out_;
};
}  // namespace mle
