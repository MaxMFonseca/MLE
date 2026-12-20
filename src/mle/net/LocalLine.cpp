#include "LocalLine.h"

#include <deque>
#include <mutex>

namespace mle {
/// One direction
struct LocalLine::Wire {
    static constexpr usize MOST = 4096;  // Packets, when nobody takes them

    std::mutex mutex;
    std::deque<Bytes> packets;
};

LocalLine::Ends LocalLine::pair() {
    Ends ret{std::make_unique<LocalLine>(), std::make_unique<LocalLine>()};
    ret.first->in_ = ret.second->out_ = std::make_shared<Wire>();
    ret.second->in_ = ret.first->out_ = std::make_shared<Wire>();
    return ret;
}

void LocalLine::send(const NetAddress& /*to*/, std::span<const u8> packet) {
    const std::scoped_lock lock{out_->mutex};
    if (out_->packets.size() < Wire::MOST) {
        out_->packets.emplace_back(packet.begin(), packet.end());
    }
}

bool LocalLine::receive(NetAddress& from, Bytes& packet) {
    const std::scoped_lock lock{in_->mutex};
    if (in_->packets.empty()) {
        return false;
    }
    from = {};
    packet = std::move(in_->packets.front());
    in_->packets.pop_front();
    return true;
}
}  // namespace mle
