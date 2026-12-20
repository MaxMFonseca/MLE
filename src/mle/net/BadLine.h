#pragma once

#include <map>
#include <memory>

#include "NetLine.h"
#include "mle/utils/RNG.h"

namespace mle {
/// Makes another line as bad as those of some players, to try a game at home. It only does this to what is sent, so both sides need one.
class BadLine final : public NetLine {
  public:
    MLE_NO_COPY_MOVE(BadLine)

    struct CreateInfo {
        f32 loss = 0.0F;    ///< The part that gets lost, 0 to 1
        f32 delay = 0.0F;   ///< Seconds
        f32 jitter = 0.0F;  ///< Up to so many seconds more, different for each packet. So they change their order.
        f32 twice = 0.0F;   ///< The part that arrives twice, 0 to 1
        f32 rate = 0.0F;    ///< Bytes in a second. What does not fit waits, and is lost when that would take more than 0.2 s. 0: there is no limit.
        u64 seed = 1;       ///< The same one loses the same packets.
    };
    using CI = CreateInfo;

    BadLine(std::unique_ptr<NetLine> line, const CI& ci);
    /// As bad as the settings net.loss, net.delay and net.jitter say. The line itself when they say nothing.
    [[nodiscard]] static std::unique_ptr<NetLine> bySettings(std::unique_ptr<NetLine> line);

    /// Sends what still waits, like the goodbye of a server.
    ~BadLine() override { update(NetTime::max()); }

    void send(const NetAddress& to, std::span<const u8> packet) override;
    bool receive(NetAddress& from, Bytes& packet) override { return line_->receive(from, packet); }
    void update(NetTime now) override;

  private:
    struct Packet {
        NetAddress to;
        Bytes bytes;
    };

    std::unique_ptr<NetLine> line_;
    const CI ci_;
    RNG rng_;
    NetTime now_{};
    NetTime free_{};  // From then on the slow line has time for the next one.
    std::multimap<NetTime, Packet> on_its_way_;
};
}  // namespace mle
