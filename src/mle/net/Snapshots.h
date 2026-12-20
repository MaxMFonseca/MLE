#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "mle/utils/Types.h"

namespace mle {
/// Which step of the server a client shows: one that is some time ago, so there is always a next one to walk to, whatever the line does.
/// One for each connection.
class SnapshotClock final {
  public:
    /// `delay` is the least, in seconds. 0 is for a server in the same program. When packets come later than that, it gets longer for a while.
    explicit SnapshotClock(f32 delay = 0.1F) :
        least_(as<f64>(delay) * 60.0),
        delay_(least_) {}

    /// A message about this step has come. All of them come before advance().
    void hear(u64 step) {
        const f64 heard = as<f64>(step);
        if (!started_ || std::abs(heard - server_ - 1.0) > FAR) {
            started_ = true;
            newest_ = heard;
            server_ = heard - 1.0;  // advance() comes next.
            shown_ = server_ - delay_;
            waited_ = 0.0;
            return;
        }
        if (heard <= newest_) {
            return;
        }
        newest_ = heard;
        const f64 off = heard - server_ - 1.0;
        server_ += std::abs(off) > STALL ? off : off * 0.1;
        // Only those that are late again and again make it longer. A single long pause does not.
        delay_ = std::min(delay_ + std::min(std::exchange(waited_, 0.0), 3.0), std::max(least_, MOST));
    }
    /// Once in every step of this program, before step()
    void advance() {
        server_ += 1.0;
        const f64 behind = server_ - delay_ - shown_ - 1.0;
        // Nobody sees that somebody walks 10% faster for a moment. After a pause it is more.
        const f64 faster = std::max(0.1, std::abs(behind) * 0.04);
        shown_ = std::abs(behind) > JUMP ? server_ - delay_ : shown_ + 1.0 + std::clamp(behind * 0.1, -faster, faster);
        if (shown_ > newest_) {
            shown_ = newest_;
            waited_ += 1.0;
        } else {
            delay_ = std::max(delay_ - 0.005, least_);
        }
    }
    /// The one to show, for Snapshots::at()
    [[nodiscard]] f64 step() const { return shown_; }

  private:
    // Steps
    static constexpr f64 FAR = 60.0;    // Then it begins anew.
    static constexpr f64 JUMP = 20.0;   // What is shown is so far away from where it should be that walking there takes too long.
    static constexpr f64 STALL = 12.0;  // One side has stood still.
    static constexpr f64 MOST = 30.0;   // Of delay

    f64 least_;
    f64 delay_;
    f64 server_ = 0.0;  // Where the server is now, as far as its messages say
    f64 newest_ = 0.0;
    f64 shown_ = 0.0;
    f64 waited_ = 0.0;  // Steps in which there was nothing newer to show
    bool started_ = false;
};

/// What the server has said about one thing, step by step. Steps may be missing, and messages may come in any order.
///
/// if (const auto two = wolf.at(clock.step())) { pos = glm::mix(two->from->pos, two->to->pos, two->t); }
template <typename T>
class Snapshots final {
  public:
    struct Pair {
        const T* from = nullptr;
        const T* to = nullptr;  ///< The same one when there is nothing newer
        f32 t = 0.0F;           ///< 0 to 1
    };

    void add(u64 step, T value) {
        const auto place = std::ranges::lower_bound(all_, step, {}, &One::step);
        if (place == all_.end() || place->step != step) {
            all_.insert(place, {.step = step, .value = std::move(value)});
        }
        if (all_.size() > MOST) {
            all_.erase(all_.begin());
        }
    }
    /// Nothing before the first one. Forgets what is older. Good until the next add().
    [[nodiscard]] std::optional<Pair> at(f64 step) {
        const auto next = std::ranges::find_if(all_, [&](const One& one) { return as<f64>(one.step) > step; });
        if (next == all_.begin()) {
            return std::nullopt;
        }
        all_.erase(all_.begin(), next - 1);
        const One& from = all_.front();
        if (all_.size() == 1) {
            return Pair{.from = &from.value, .to = &from.value};
        }
        return Pair{.from = &from.value, .to = &all_[1].value, .t = as<f32>((step - as<f64>(from.step)) / as<f64>(all_[1].step - from.step))};
    }
    /// The newest step that somebody has said something about
    [[nodiscard]] u64 newest() const { return all_.empty() ? 0 : all_.back().step; }

  private:
    struct One {
        u64 step = 0;
        T value{};
    };
    static constexpr usize MOST = 64;

    std::vector<One> all_;  // The oldest one comes first.
};
}  // namespace mle
