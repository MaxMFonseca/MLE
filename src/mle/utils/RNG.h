#pragma once

#include <algorithm>
#include <array>
#include <functional>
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

    // The two ends of a range may come in any order.

    /// Whole numbers from min to max, both included.
    i64 rngi(i64 min, i64 max);
    u64 rngu(u64 min, u64 max);
    /// From min up to, but not including, max.
    f32 rngf(f32 min, f32 max);
    /// From 0 up to, but not including, 1.
    f32 rngf() { return rngf(0.0F, 1.0F); }
    /// True with this chance, from 0 to 1.
    bool maybe(f32 chance = 0.5F);

    /// There has to be at least one.
    template <typename T, usize N>
    T& pick(std::span<T, N> items) {
        MLE_CHECK(!items.empty(), "nothing to pick from");
        return items[rngu(0, items.size() - 1)];
    }

    /// More often an item with a larger weight: rng.pick(std::span{drops}, &Drop::weight)
    /// Never one with a weight of 0, below 0 or NaN, and nullptr when there is no other.
    template <typename T, usize N, typename F>
    T* pick(std::span<T, N> items, const F& weight) {
        const auto weight_of = [&](const T& item) {
            const auto w = as<f64>(std::invoke(weight, item));
            return w > 0.0 ? std::min(w, as<f64>(max<f32>())) : 0.0;
        };
        f64 sum = 0.0;
        for (const auto& item : items) {
            sum += weight_of(item);
        }
        f64 rest = as<f64>(next64() >> 11U) * 0x1.0p-53 * sum;
        T* ret = nullptr;
        for (auto& item : items) {
            if (const f64 w = weight_of(item); w > 0.0) {
                ret = &item;
                if (rest < w) {
                    break;
                }
                rest -= w;
            }
        }
        return ret;
    }

    template <typename T, usize N>
    void shuffle(std::span<T, N> items) {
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
