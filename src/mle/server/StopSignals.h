#pragma once

#include <atomic>

#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
/// While it exists, Ctrl+C and the wish of the system to end this program only set a flag, so everything can be saved. When that takes long, Ctrl+C more than a
/// second later ends it at once.
/// One object at a time.
class StopSignals final {
  public:
    MLE_NO_COPY_MOVE(StopSignals)

    StopSignals();
    ~StopSignals();

    [[nodiscard]] static bool caught() { return caught_.load(std::memory_order_relaxed); }

  private:
    static inline std::atomic<bool> caught_ = false;
    static_assert(std::atomic<bool>::is_always_lock_free);
#ifdef _WIN32
    static inline std::atomic<bool> has_ended_ = false;
    static int __stdcall onEvent(unsigned long type);
#else
    static void onSignal(int signal);
#endif
    static inline std::atomic<i64> first_ = 0;  // Milliseconds
    static_assert(std::atomic<i64>::is_always_lock_free);
    /// Whether this one ends the program at once
    static bool isImpatient();
};
}  // namespace mle
