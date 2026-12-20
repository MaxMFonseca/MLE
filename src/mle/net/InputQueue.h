#pragma once

#include <algorithm>
#include <map>
#include <optional>
#include <utility>

#include "mle/utils/Types.h"

namespace mle {
/// The inputs of one client on the server. Each step takes one, whatever the line and the clock of the client do. So nobody gets faster by sending more.
///
/// for (const auto& [number, input] : message.inputs) { queue.add(number, input); }
/// const auto input = queue.next();  // In every step. Without a new one, take the last one again, but not what was pressed in it.
///
/// When some have to be left out, because the client is ahead, `input.merge(earlier)` can keep what was pressed in them.
template <typename Input>
class InputQueue final {
  public:
    void add(u32 number, Input input) {
        if (number <= last_ || !waiting_.try_emplace(number, std::move(input)).second) {
            return;
        }
        if (waiting_.size() > MOST) {
            leaveOneOut();
        }
    }
    [[nodiscard]] std::optional<Input> next() {
        // Some have to wait when the line is uneven. But when there are always some left, they only make everything late.
        least_ = std::min(least_, waiting_.size());
        if (++steps_ == WINDOW) {
            if (least_ > SPARE) {
                leaveOneOut();
            }
            steps_ = 0;
            least_ = MOST;
        }
        if (waiting_.empty()) {
            return std::nullopt;
        }
        auto first = waiting_.extract(waiting_.begin());
        last_ = first.key();
        return std::move(first.mapped());
    }
    /// The number of the input that next() has given last. The client has to know it, see Prediction::confirm().
    [[nodiscard]] u32 last() const { return last_; }

  private:
    static constexpr usize MOST = 30;
    static constexpr usize SPARE = 2;  // The one that next() takes, and one more
    static constexpr u32 WINDOW = 60;

    void leaveOneOut() {
        auto first = waiting_.extract(waiting_.begin());
        last_ = first.key();
        if constexpr (requires(Input& input) { input.merge(input); }) {
            if (!waiting_.empty()) {
                waiting_.begin()->second.merge(first.mapped());
            }
        }
    }

    std::map<u32, Input> waiting_;
    u32 last_ = 0;
    usize least_ = MOST;
    u32 steps_ = 0;
};
}  // namespace mle
