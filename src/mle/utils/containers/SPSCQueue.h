#pragma once

#include <algorithm>
#include <atomic>
#include <bit>
#include <optional>
#include <utility>
#include <vector>

#include "mle/core/Consts.h"
#include "mle/utils/Utils.h"

namespace mle {
/// A queue of a fixed size from one thread to another. Neither ever waits, so the audio device and the profiler can use it.
template <typename T>
class SPSCQueue final {
  public:
    MLE_NO_COPY_MOVE(SPSCQueue)

    /// The capacity is rounded up to a power of two.
    explicit SPSCQueue(usize capacity) :
        slots_(std::bit_ceil(std::max<usize>(capacity, 1))) {}
    ~SPSCQueue() = default;

    [[nodiscard]] usize capacity() const { return slots_.size(); }

    /// Whether this many values have a place. Only for the writing thread.
    [[nodiscard]] bool fits(usize count) {
        const usize tail = tail_.load(std::memory_order_relaxed);
        if (slots_.size() - (tail - head_seen_) >= count) {
            return true;
        }
        head_seen_ = head_.load(std::memory_order_acquire);
        return slots_.size() - (tail - head_seen_) >= count;
    }

    /// Returns false when it is full, and leaves the value where it was.
    template <typename U>
    [[nodiscard]] bool push(U&& value) {
        if (!fits(1)) {
            return false;
        }
        const usize tail = tail_.load(std::memory_order_relaxed);
        slots_[tail & (slots_.size() - 1)] = std::forward<U>(value);
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    [[nodiscard]] bool empty() const { return tail_.load(std::memory_order_acquire) == head_.load(std::memory_order_acquire); }

    [[nodiscard]] std::optional<T> pop() {
        const usize head = head_.load(std::memory_order_relaxed);
        if (head == tail_seen_) {
            tail_seen_ = tail_.load(std::memory_order_acquire);
            if (head == tail_seen_) {
                return std::nullopt;
            }
        }
        std::optional<T> value{std::exchange(slots_[head & (slots_.size() - 1)], T{})};
        head_.store(head + 1, std::memory_order_release);
        return value;
    }

  private:
    std::vector<T> slots_;
    // Counters that only grow. Each thread remembers what it saw of the other one, because looking is what costs time.
    alignas(CACHELINE) std::atomic<usize> tail_ = 0;
    usize head_seen_ = 0;
    alignas(CACHELINE) std::atomic<usize> head_ = 0;
    usize tail_seen_ = 0;
};
}  // namespace mle
