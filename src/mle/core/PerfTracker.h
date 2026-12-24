#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include "mle/core/Service.h"
#include "mle/utils/Utils.h"

namespace mle {
class PerfNewSamplesListener;
using PerfNewSamplesListenerRef = PerfNewSamplesListener*;
using PerfNewSamplesListenerHnd = std::unique_ptr<PerfNewSamplesListener>;

/// Measures how long parts of the code take: MLE_PERF_SCOPE("ClientUpdate.GameLayer")
class PerfTracker final {
    MLE_SERVICE(PerfTracker)

  public:
    using CounterId = u32;
    using Clock = std::chrono::steady_clock;

    class Scoped final {
      public:
        MLE_NO_COPY_MOVE(Scoped)

        explicit Scoped(CounterId id) :
            id_(id),
            t0_(Clock::now()) {}
        ~Scoped() { record(id_, Clock::now() - t0_); }

      private:
        CounterId id_;
        Clock::time_point t0_;
    };

    struct Sample {
        std::string name;
        u64 last_sec_ns{0};
        f64 per_call_us{0.0};
        u64 calls_last_sec{0};
    };
    using Samples = std::vector<Sample>;
    using NewSamplesCallback = std::move_only_function<void(const Samples& samples)>;

  public:
    void init();
    void shutdown();

    /// The same name always has the same id, for the whole life of the program.
    static CounterId registerCounter(const char* name);
    /// Safe from every thread. Does nothing while the service is not running.
    static void record(CounterId id, std::chrono::nanoseconds ns);

    void addNewSamplesListener(PerfNewSamplesListenerRef l);
    void removeNewSamplesListener(PerfNewSamplesListenerRef l);

  private:
    static constexpr usize MAX_COUNTERS = 1024;

    struct Entry {
        u64 ns{0};
        u64 calls{0};
    };
    struct AtomicEntry {
        std::atomic<u64> ns{0};
        std::atomic<u64> calls{0};
    };

    void update(const std::stop_token& st);
    void publish();

  private:
    std::array<AtomicEntry, MAX_COUNTERS> entries_;
    std::array<Entry, MAX_COUNTERS> lifetime_;  // Only the update thread, and shutdown() after it
    Clock::time_point first_time_;

    std::mutex new_samples_listeners_mtx_;
    std::set<PerfNewSamplesListenerRef> new_samples_listeners_;

    std::mutex wait_mtx_;
    std::condition_variable_any wait_cv_;
    std::jthread update_thread_;
};

/// Gets the numbers of the last second, on the thread of the tracker.
class PerfNewSamplesListener final {
  public:
    MLE_NO_COPY_MOVE(PerfNewSamplesListener)

    using CbFn = PerfTracker::NewSamplesCallback;

    explicit PerfNewSamplesListener(CbFn&& cb) :
        cb_(std::move(cb)) {
        PerfTracker::i().addNewSamplesListener(this);
    }
    ~PerfNewSamplesListener() { PerfTracker::i().removeNewSamplesListener(this); }

  private:
    friend class PerfTracker;
    CbFn cb_;
};
}  // namespace mle

// NOLINTBEGIN(cppcoreguidelines-macro-usage)

#define MLE_PERF_ID(name_literal)                                                \
    []() {                                                                       \
        static const auto _id = mle::PerfTracker::registerCounter(name_literal); \
        return _id;                                                              \
    }()

/// Measures from here to the end of the block.
#define MLE_PERF_SCOPE(name_literal)           \
    mle::PerfTracker::Scoped _mle_perf_scope { \
        MLE_PERF_ID(name_literal)              \
    }

// NOLINTEND(cppcoreguidelines-macro-usage)
