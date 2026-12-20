#pragma once

#include <memory>

#include "NetLine.h"

namespace mle {
/// The real network. Nothing on it is secret, and everybody can send to it.
class UdpLine final : public NetLine {
  public:
    MLE_NO_COPY_MOVE(UdpLine)

    /// FAILED_TO_OPEN: usually another program has this port. With 0 the system takes one that is free. Logs when it fails.
    [[nodiscard]] static Expected<std::unique_ptr<UdpLine>> open(u16 port);
    ~UdpLine() override;

    void send(const NetAddress& to, std::span<const u8> packet) override;
    bool receive(NetAddress& from, Bytes& packet) override;

    [[nodiscard]] u16 port() const { return port_; }

  private:
    UdpLine() = default;

  private:
    u64 socket_ = 0;  // Windows has larger numbers for them.
    bool only_ipv4_ = false;
    u16 port_ = 0;
};
}  // namespace mle
