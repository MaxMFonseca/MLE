#pragma once

#include <array>
#include <span>
#include <utility>

#include "mle/core/Assert.h"
#include "mle/utils/Utils.h"

namespace mle {
/// Random numbers that are the same on every system for the same seed. Small and copyable, so a save game can hold it.
/// The generator is PCG32 (O'Neill, pcg-random.org). Not for secrets.
class RNG final {
  public:
    /// Different on every run.
    RNG();
    explicit RNG(u64 seed) { reseed(seed); }

    void reseed(u64 seed);

    u32 next();

    /// Whole numbers from min to max, both included.
    i64 rngi(i64 min, i64 max);
    u64 rngu(u64 min, u64 max);
    /// From min up to, but not including, max.
    f32 rngf(f32 min, f32 max);
    /// From 0 up to, but not including, 1.
    f32 rngf() { return rngf(0.0F, 1.0F); }
    /// True with this chance, from 0 to 1.
    bool maybe(f32 chance = 0.5F);

    template <typename T>
    T& pick(std::span<T> items) {
        MLE_ASSERT(!items.empty());
        return items[rngu(0, items.size() - 1)];
    }

    template <typename T>
    void shuffle(std::span<T> items) {
        for (usize i = items.size(); i > 1; --i) {
            std::swap(items[i - 1], items[rngu(0, i - 1)]);
        }
    }

    using State = std::array<u64, 2>;
    [[nodiscard]] State state() const { return {state_, inc_}; }
    void setState(const State& s) {
        state_ = s[0];
        inc_ = s[1] | 1U;
    }

  private:
    u64 next64() {
        const u64 high = next();
        return (high << 32U) | next();
    }
    /// From 0 to max, every value equally likely.
    u64 below(u64 max);

    u64 state_{};
    u64 inc_{1};
};

/// One generator per thread, for effects and everything else that does not need a seed.
struct ThreadRNG {
    static RNG& i() {
        thread_local RNG instance;
        return instance;
    }
};
}  // namespace mle
