#pragma once

#include <array>
#include <atomic>

#include "mle/core/Consts.h"
#include "mle/utils/Utils.h"

namespace mle {
/// Hands the newest value from one thread to another, and neither ever waits.
/// Values the reader is too slow for are skipped, so nothing that has to arrive belongs in here: see Mailbox and SPSCQueue.
///
/// Writer:  latest.write() = packet;
///          latest.publish();
/// Reader:  const auto& packet = latest.read();
template <typename T>
class Latest final {
  public:
    MLE_NO_COPY_MOVE(Latest)

    Latest() = default;
    ~Latest() = default;

    /// What the next publish() hands over. It holds some older value: overwrite all of it.
    [[nodiscard]] T& write() { return buffers_.at(back_); }

    /// Returns false when nobody has read the value before this one.
    bool publish() {
        const u8 old = middle_.exchange(back_ | FRESH, std::memory_order_acq_rel);
        back_ = old & INDEX;
        return (old & FRESH) == 0;
    }

    /// Which of its three buffers write() returns, for data that is stored somewhere else but handed over together with it.
    [[nodiscard]] u8 writeIndex() const { return back_; }

    /// Forgets everything. Only while the other thread does not use it.
    void reset() { buffers_ = {}; }

    /// Whether read() is going to return something else than the last time.
    [[nodiscard]] bool hasNew() const { return (middle_.load(std::memory_order_relaxed) & FRESH) != 0; }

    /// The newest value, or a default one before the first publish(). It belongs to the reader until the next read().
    [[nodiscard]] T& read() {
        if (hasNew()) {
            front_ = middle_.exchange(front_, std::memory_order_acq_rel) & INDEX;
        }
        return buffers_.at(front_);
    }

  private:
    static constexpr u8 INDEX = 0b011;
    static constexpr u8 FRESH = 0b100;

    // back_, middle_ and front_ always are three different buffers, so the two threads cannot meet in one.
    std::array<T, 3> buffers_{};
    alignas(CACHELINE) u8 back_ = 0;
    alignas(CACHELINE) std::atomic<u8> middle_ = 1;
    alignas(CACHELINE) u8 front_ = 2;
};
}  // namespace mle
