#pragma once

#include <mutex>
#include <utility>
#include <vector>

#include "mle/utils/Utils.h"

namespace mle {
/// From many threads to one. Nothing gets lost, and the reader takes everything at once, so the lock is never held for long.
template <typename T>
class Mailbox final {
  public:
    MLE_NO_COPY_MOVE(Mailbox)

    Mailbox() = default;
    ~Mailbox() = default;

    void send(T value) {
        std::scoped_lock lock(mutex_);
        items_.push_back(std::move(value));
    }

    /// Everything since the last call, oldest first.
    [[nodiscard]] std::vector<T> take() {
        std::scoped_lock lock(mutex_);
        return std::exchange(items_, {});
    }

    /// The same without a new allocation every time: the memory of `into` goes back in here.
    void take(std::vector<T>& into) {
        into.clear();
        std::scoped_lock lock(mutex_);
        into.swap(items_);
    }

    [[nodiscard]] bool empty() const {
        std::scoped_lock lock(mutex_);
        return items_.empty();
    }

  private:
    mutable std::mutex mutex_;
    std::vector<T> items_;
};
}  // namespace mle
