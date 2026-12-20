#pragma once

#include <algorithm>
#include <iterator>
#include <ranges>
#include <utility>
#include <vector>

#include "FramePacket.h"
#include "mle/core/Threads.h"
#include "mle/utils/Utils.h"
#include "mle/utils/containers/Mailbox.h"

namespace mle {
namespace detail {
/// The packet that the main thread is making now, see Renderer::packet().
const FramePacket& openPacket();
}  // namespace detail

/// For the render thread, and nothing of it gets lost: bursts of particles, new letters. A packet can be skipped when a newer one is there, so what
/// happens only once does not belong into it.
///
/// bursts_.send(Burst{.pos = pos});                                       // On the main thread, for example in simulate()
/// bursts_.receive(packet, [&](Burst& burst, u64 step) { start(burst); });  // On the render thread, in add() and in skip() of a GamePass
template <typename T>
class PacketQueue final {
  public:
    MLE_NO_COPY_MOVE(PacketQueue)
    PacketQueue() = default;
    ~PacketQueue() = default;

    /// Main thread, at any time.
    void send(T value) {
        const FramePacket& packet = detail::openPacket();
        sent_.send({.value = std::move(value), .packet = packet.number, .step = packet.time.step});
    }

    /// Render thread. Calls fn(T& value, u64 step) for everything that was sent until this packet was published, in the same order. It does so once, with
    /// the first packet that is drawn. The step is the last one that had run or was running, as in FramePacket::time.
    template <typename F>
    void receive(const FramePacket& packet, F fn) {
        MLE_ASSERT_THREAD(RENDER);
        sent_.take(new_);
        std::ranges::move(new_, std::back_inserter(waiting_));
        const auto later = std::ranges::find_if(waiting_, [&](const Item& item) { return item.packet > packet.number; });
        for (Item& item : std::ranges::subrange(waiting_.begin(), later)) {
            fn(item.value, item.step);
        }
        waiting_.erase(waiting_.begin(), later);
    }

  private:
    struct Item {
        T value;
        u64 packet;
        u64 step;
    };

    Mailbox<Item> sent_;
    std::vector<Item> new_;      // These two are only for the render thread.
    std::vector<Item> waiting_;  // For their packet
};
}  // namespace mle
