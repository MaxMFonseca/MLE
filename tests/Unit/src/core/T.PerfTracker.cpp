#include <chrono>
#include <thread>
#include <vector>

#include "TestUtils.h"
#include "mle/core/PerfTracker.h"

using namespace std::chrono_literals;

TEST(PerfTracker, SameNameIsTheSameCounter) {
    const auto a = PerfTracker::registerCounter("test.a");
    EXPECT_EQ(PerfTracker::registerCounter("test.a"), a);
    EXPECT_NE(PerfTracker::registerCounter("test.b"), a);
}

TEST(PerfTracker, IgnoresEverythingWhileNotRunning) {
    PerfTracker::record(PerfTracker::registerCounter("test.stopped"), 1ms);
    const ServiceScope<PerfTracker> tracker;
    bool called = false;
    const PerfNewSamplesListener listener{[&](const PerfTracker::Samples& samples) {
        called = true;
        EXPECT_TRUE(samples.empty());
    }};
    PerfTracker::i().publish();
    EXPECT_TRUE(called);
}

TEST(PerfTracker, AddsUpWhatAllThreadsRecorded) {
    const ServiceScope<PerfTracker> tracker;
    const auto id = PerfTracker::registerCounter("test.threads");
    {
        std::vector<std::jthread> threads;
        for (int i = 0; i < 4; ++i) {
            threads.emplace_back([id] {
                for (int n = 0; n < 1000; ++n) {
                    PerfTracker::record(id, 2us);
                }
            });
        }
    }

    // The tracker's own thread may have published a part of it already.
    PerfTracker::i().publish();
    const auto& total = PerfTracker::i().lifetime_.at(id);
    EXPECT_EQ(total.calls, 4000U);
    EXPECT_EQ(total.ns, 8'000'000U);
}

TEST(PerfTracker, ListenersGetEachSecondOnItsOwn) {
    const ServiceScope<PerfTracker> tracker;
    const auto id = PerfTracker::registerCounter("test.listener");
    PerfTracker::Samples got;
    const PerfNewSamplesListener listener{[&](const PerfTracker::Samples& samples) { got = samples; }};

    PerfTracker::record(id, 10us);
    PerfTracker::record(id, 30us);
    PerfTracker::i().publish();
    ASSERT_EQ(got.size(), 1U);
    EXPECT_EQ(got[0].name, "test.listener");
    EXPECT_EQ(got[0].calls_last_sec, 2U);
    EXPECT_DOUBLE_EQ(got[0].per_call_us, 20.0);

    PerfTracker::i().publish();
    EXPECT_TRUE(got.empty());
}

TEST(PerfTracker, StopsWithoutWaitingForTheNextSecond) {
    const auto start = PerfTracker::Clock::now();
    {
        const ServiceScope<PerfTracker> tracker;
    }
    EXPECT_LT(PerfTracker::Clock::now() - start, 900ms);
}
