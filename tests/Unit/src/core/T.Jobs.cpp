#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <semaphore>
#include <thread>
#include <vector>

#include "TestUtils.h"
#include "mle/core/Jobs.h"

using namespace std::chrono_literals;

namespace {
// Jobs can still run while the service stops. What they use has to be declared before it.

/// Lets a job wait for the test. A test that is wrong fails after a while instead of hanging.
class Gate final {
  public:
    void open(int count = 1) { semaphore_.release(count); }
    void pass() { EXPECT_TRUE(semaphore_.try_acquire_for(20s)) << "nobody opened the gate"; }

  private:
    std::counting_semaphore<> semaphore_{0};
};

/// Which job ran when.
class Order final {
  public:
    void add(int id) {
        std::scoped_lock lock(mutex_);
        ids_.push_back(id);
    }
    [[nodiscard]] std::vector<int> ids() const {
        std::scoped_lock lock(mutex_);
        return ids_;
    }

  private:
    mutable std::mutex mutex_;
    std::vector<int> ids_;
};

/// The same must happen with any number of workers.
class JobsTest : public ::testing::TestWithParam<i32> {
  protected:
    ServiceScope<Jobs> jobs_{Jobs::CI{.workers = GetParam()}};
};
INSTANTIATE_TEST_SUITE_P(Workers, JobsTest, ::testing::Values(0, 1, 3), ::testing::PrintToStringParamName());
}  // namespace

TEST_P(JobsTest, RunsAndWaits) {
    std::atomic<int> sum = 0;
    std::vector<JobHnd> hnds;
    for (int i = 1; i <= 100; ++i) {
        hnds.push_back(Jobs::i().run({}, [&sum, i] { sum += i; }));
    }
    for (const auto& hnd : hnds) {
        Jobs::i().wait(hnd);
        EXPECT_TRUE(hnd.done());
    }
    EXPECT_EQ(sum, 5050);
    EXPECT_TRUE(JobHnd{}.done()) << "an empty one never is in the way";
    Jobs::i().wait(JobHnd{});
}

TEST_P(JobsTest, StartsAfterWhatItNeeds) {
    Order order;
    const auto a = Jobs::i().run({.name = "a"}, [&] {
        std::this_thread::sleep_for(5ms);
        order.add(1);
    });
    const auto b = Jobs::i().run({.name = "b", .after = {a}}, [&] { order.add(2); });
    const auto c = Jobs::i().run({.name = "c", .after = {a, b, JobHnd{}}}, [&] { order.add(3); });
    Jobs::i().wait(c);
    EXPECT_EQ(order.ids(), (std::vector<int>{1, 2, 3}));
}

TEST_P(JobsTest, JobsCanStartAndWaitForOthers) {
    // Every level blocks a thread, and there are far fewer threads than levels.
    std::function<int(int)> fib = [&](int n) {
        if (n < 2) {
            return n;
        }
        int a = 0;
        const auto left = Jobs::i().run({.prio = JobPrio::FRAME}, [&] { a = fib(n - 1); });
        const int b = fib(n - 2);
        Jobs::i().wait(left);
        return a + b;
    };
    int result = 0;
    Jobs::i().wait(Jobs::i().run({}, [&] { result = fib(12); }));
    EXPECT_EQ(result, 144);
}

TEST_P(JobsTest, NothingIsHeldAfterwards) {
    const auto value = std::make_shared<int>(1);
    const auto hnd = Jobs::i().run({}, [value] {});
    Jobs::i().wait(hnd);
    EXPECT_EQ(value.use_count(), 1);
}

TEST_P(JobsTest, ParallelForVisitsEverythingOnce) {
    constexpr usize GRAIN = 64;
    for (const usize count : {0UZ, 1UZ, GRAIN, GRAIN + 1, 100'000UZ}) {
        std::vector<u8> visits(count, 0);
        std::atomic<usize> parts = 0;
        Jobs::i().parallelFor("test", count, GRAIN, [&](usize begin, usize end) {
            EXPECT_EQ(begin % GRAIN, 0U);
            EXPECT_EQ(end, std::min(begin + GRAIN, count));
            ++parts;
            for (usize i = begin; i < end; ++i) {
                ++visits[i];
            }
        });
        EXPECT_EQ(parts, (count + GRAIN - 1) / GRAIN);
        EXPECT_EQ(std::ranges::count(visits, 1), as<isize>(count));
    }
}

TEST_P(JobsTest, ParallelForInAJobThatBecomesImportant) {
    Gate started;
    std::atomic<int> sum = 0;
    const auto job = Jobs::i().run({.prio = JobPrio::BACKGROUND}, [&] {
        started.open();
        std::this_thread::sleep_for(5ms);  // wait() changes the priority now, parallelFor() reads it
        Jobs::i().parallelFor("test", 8, 1, [&](usize, usize) { ++sum; });
    });
    started.pass();
    Jobs::i().wait(job);
    EXPECT_EQ(sum, 8);
}

TEST_P(JobsTest, ParallelForInsideParallelFor) {
    std::vector<std::vector<int>> rows(40, std::vector<int>(40, 0));
    Jobs::i().parallelFor("rows", rows.size(), 1, [&](usize begin, usize end) {
        for (usize y = begin; y < end; ++y) {
            Jobs::i().parallelFor("columns", rows[y].size(), 7, [&, y](usize first, usize last) {
                for (usize x = first; x < last; ++x) {
                    rows[y][x] += as<int>((y * 100) + x);
                }
            });
        }
    });
    for (usize y = 0; y < rows.size(); ++y) {
        for (usize x = 0; x < rows[y].size(); ++x) {
            ASSERT_EQ(rows[y][x], (y * 100) + x);
        }
    }
}

namespace {
/// Starts 2,000 jobs that need up to three earlier ones, and counts those that ran too early.
int runRandomGraph(u64 seed) {
    constexpr usize COUNT = 2000;
    RNG rng{seed};
    std::vector<std::atomic<bool>> done(COUNT);
    std::vector<JobHnd> hnds;
    std::atomic<int> too_early = 0;
    for (usize i = 0; i < COUNT; ++i) {
        std::vector<usize> needs;
        std::vector<JobHnd> after;
        for (u64 n = i > 0 ? rng.rngu(0, 3) : 0; n > 0; --n) {
            needs.push_back(rng.rngu(i > 50 ? i - 50 : 0, i - 1));
            after.push_back(hnds[needs.back()]);
        }
        const auto prio = as<JobPrio>(rng.rngu(0, 2));
        hnds.push_back(Jobs::i().run({.prio = prio, .after = std::move(after)}, [&, i, needs = std::move(needs)] {
            for (const usize n : needs) {
                too_early += done[n] ? 0 : 1;
            }
            done[i] = true;
        }));
    }
    for (const auto& hnd : hnds) {
        Jobs::i().wait(hnd);
    }
    EXPECT_TRUE(std::ranges::all_of(done, [](const auto& d) { return d.load(); }));
    return too_early;
}
}  // namespace

TEST_P(JobsTest, RandomGraph) {
    for (const u64 seed : {1U, 2U, 3U}) {
        EXPECT_EQ(runRandomGraph(seed), 0);
    }
}

TEST(Jobs, ParallelForWaitsForASlowHelper) {
    Gate helping;
    std::atomic<int> finished = 0;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    Jobs::i().parallelFor("test", 2, 1, [&](usize, usize) {
        if (threads::currentRole() == ThreadRole::MAIN) {
            helping.pass();
        } else {
            helping.open();
            std::this_thread::sleep_for(5ms);  // The main thread has nothing left to do and sleeps
        }
        ++finished;
    });
    EXPECT_EQ(finished, 2);
}

TEST(Jobs, WakeASleepingWorker) {
    Gate ran;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    for (int i = 0; i < 3; ++i) {
        std::this_thread::sleep_for(5ms);  // The worker sleeps by now, and nobody helps it
        (void)Jobs::i().run({}, [&] { ran.open(); });
        ran.pass();
    }
}

TEST(Jobs, WakeEverybodyWhoWaits) {
    Gate waiting;
    Gate first;
    Gate second;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 3}};
    const auto a = Jobs::i().run({}, [&] { first.pass(); });
    const auto b = Jobs::i().run({}, [&] { second.pass(); });
    (void)Jobs::i().run({}, [&waiting, a] {
        waiting.open();
        Jobs::i().wait(a);
    });
    waiting.pass();
    std::this_thread::sleep_for(5ms);  // The job above waits first, but b ends first
    const std::jthread later([&] {
        std::this_thread::sleep_for(5ms);
        second.open();
    });
    Jobs::i().wait(b);
    first.open();
}

TEST(Jobs, ImportantOnesFirstThenTheOldest) {
    Gate gate;
    Order order;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    (void)Jobs::i().run({}, [&] { gate.pass(); });  // Keeps the only worker busy until all are there.
    const auto last = Jobs::i().run({.prio = JobPrio::BACKGROUND}, [&] { order.add(4); });
    (void)Jobs::i().run({.prio = JobPrio::NORMAL}, [&] { order.add(2); });
    (void)Jobs::i().run({.prio = JobPrio::NORMAL}, [&] { order.add(3); });
    (void)Jobs::i().run({.prio = JobPrio::FRAME}, [&] { order.add(1); });
    gate.open();
    while (!last.done()) {
        std::this_thread::yield();
    }
    EXPECT_EQ(order.ids(), (std::vector<int>{1, 2, 3, 4}));
}

TEST(Jobs, WaitingMakesAJobImportant) {
    Gate started;
    Gate gate;
    Gate helped;
    Order order;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    (void)Jobs::i().run({}, [&] {
        started.open();
        gate.pass();
    });
    started.pass();
    const auto normal = Jobs::i().run({}, [&] { order.add(2); });
    const auto half = [&] {
        order.add(1);
        if (threads::currentRole() == ThreadRole::MAIN) {
            gate.open();
            helped.pass();
        } else {
            helped.open();
        }
    };
    const auto a = Jobs::i().run({.prio = JobPrio::BACKGROUND}, half);
    const auto b = Jobs::i().run({.prio = JobPrio::BACKGROUND}, half);
    // This thread runs one half. The worker has to take the other one before the NORMAL job.
    Jobs::i().wait(Jobs::i().run({.prio = JobPrio::BACKGROUND, .after = {a, b}}, [] {}));
    Jobs::i().wait(normal);
    EXPECT_EQ(order.ids(), (std::vector<int>{1, 1, 2}));
}

TEST(Jobs, WhatAnImportantOneNeedsIsImportantToo) {
    Gate gate;
    Order order;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    (void)Jobs::i().run({}, [&] { gate.pass(); });  // Keeps the only worker busy until all are there.
    const auto last = Jobs::i().run({}, [&] { order.add(3); });
    const auto needed = Jobs::i().run({.prio = JobPrio::BACKGROUND}, [&] { order.add(1); });
    (void)Jobs::i().run({.prio = JobPrio::FRAME, .after = {needed}}, [&] { order.add(2); });
    gate.open();
    while (!last.done()) {  // Not wait(): then this thread would help, and the worker would not have to choose.
        std::this_thread::yield();
    }
    EXPECT_EQ(order.ids(), (std::vector<int>{1, 2, 3}));
}

TEST(Jobs, WaitingNeverPicksUpBackgroundWork) {
    Gate started;
    Gate gate;
    auto background_role = ThreadRole::OTHER;
    auto frame_role = ThreadRole::OTHER;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    const auto blocked = Jobs::i().run({.prio = JobPrio::FRAME}, [&] {
        started.open();
        gate.pass();
    });
    started.pass();
    const auto background = Jobs::i().run({.prio = JobPrio::BACKGROUND}, [&] { background_role = threads::currentRole(); });
    (void)Jobs::i().run({.prio = JobPrio::FRAME}, [&] {
        frame_role = threads::currentRole();
        gate.open();
    });
    // Only the FRAME job ends the wait, and only this thread is free to run it.
    Jobs::i().wait(blocked);
    EXPECT_EQ(frame_role, ThreadRole::MAIN);
    while (!background.done()) {
        std::this_thread::yield();
    }
    EXPECT_EQ(background_role, ThreadRole::WORKER);
}

TEST(Jobs, HelpersOfBackgroundWorkAreBackgroundWork) {
    Gate started;
    Gate gate;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    (void)Jobs::i().run({.prio = JobPrio::BACKGROUND}, [&] {
        Jobs::i().parallelFor("test", 2, 1, [&](usize, usize) {
            EXPECT_EQ(threads::currentRole(), ThreadRole::WORKER);
            started.open();
            gate.pass();
        });
    });
    started.pass();
    Jobs::i().wait(Jobs::i().run({.prio = JobPrio::FRAME}, [] {}));  // Must not take part in it
    gate.open(2);
    started.pass();
}

TEST(Jobs, OneWorkerStaysFreeOfBackgroundWork) {
    Gate started;
    Gate gate;
    Gate normal;
    std::atomic<int> running = 0;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 2}};
    for (int i = 0; i < 3; ++i) {
        (void)Jobs::i().run({.prio = JobPrio::BACKGROUND}, [&] {
            ++running;
            started.open();
            gate.pass();
        });
    }
    started.pass();
    std::this_thread::sleep_for(5ms);  // Time for the other worker to take one too, which it must not do
    (void)Jobs::i().run({}, [&] { normal.open(); });
    normal.pass();
    EXPECT_EQ(running, 1);
    gate.open(3);
    started.pass();  // One after the other, but all of them run
    started.pass();
}

TEST(Jobs, RunsOnceEvenIfItNeedsTheSameJobTwice) {
    Gate gate;
    std::atomic<int> runs = 0;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    const auto needed = Jobs::i().run({}, [&] { gate.pass(); });
    const auto job = Jobs::i().run({.after = {needed, needed}}, [&] { ++runs; });
    gate.open();
    Jobs::i().wait(job);
    EXPECT_EQ(runs, 1);
}

TEST(Jobs, LanesRunOnTheirOwnThread) {
    auto main_role = ThreadRole::OTHER;
    auto render_role = ThreadRole::OTHER;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    const auto main_job = Jobs::i().run({.lane = JobLane::MAIN}, [&] { main_role = threads::currentRole(); });
    const auto render_job = Jobs::i().run({.lane = JobLane::RENDER, .after = {main_job}}, [&] { render_role = threads::currentRole(); });
    EXPECT_FALSE(main_job.done());

    Jobs::i().runLane(JobLane::MAIN);
    EXPECT_TRUE(main_job.done());
    EXPECT_FALSE(render_job.done());

    std::jthread([] {
        threads::setCurrent(ThreadRole::RENDER, "render");
        Jobs::i().runLane(JobLane::RENDER);
    }).join();
    EXPECT_TRUE(render_job.done());
    EXPECT_EQ(main_role, ThreadRole::MAIN);
    EXPECT_EQ(render_role, ThreadRole::RENDER);
}

TEST(Jobs, WithoutThreadsALaneRunsWhatWaitedForIt) {
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0}};
    const auto lane = Jobs::i().run({.lane = JobLane::MAIN}, [] {});
    const auto next = Jobs::i().run({.after = {lane}}, [] {});
    EXPECT_FALSE(next.done());
    Jobs::i().runLane(JobLane::MAIN);
    EXPECT_TRUE(next.done());
}

TEST(Jobs, WhatAJobHoldsIsGoneBeforeItIsDone) {
    JobHnd job;
    bool done = true;
    const auto look = [&](auto) { done = job.done(); };
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0}};
    job = Jobs::i().run({.lane = JobLane::MAIN}, [held = std::shared_ptr<void>(nullptr, look)] {});
    Jobs::i().runLane(JobLane::MAIN);
    EXPECT_TRUE(job.done());
    EXPECT_FALSE(done) << "when the held object was destroyed";
}

TEST(Jobs, ALaneDoesNotRunWhatItStartsItself) {
    int runs = 0;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    std::function<void()> again = [&] {
        ++runs;
        (void)Jobs::i().run({.lane = JobLane::MAIN}, again);
    };
    again();
    Jobs::i().runLane(JobLane::MAIN);
    Jobs::i().runLane(JobLane::MAIN);
    EXPECT_EQ(runs, 3) << "once per frame, not forever";
}

TEST(Jobs, WaitingRunsTheOwnLane) {
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    // A worker needs something from the thread that waits for that worker.
    const auto check_lane = [](JobLane lane, ThreadRole role) {
        auto ran_on = ThreadRole::OTHER;
        Jobs::i().wait(Jobs::i().run({}, [&] {
            std::this_thread::sleep_for(5ms);  // The other thread sleeps by now
            Jobs::i().wait(Jobs::i().run({.lane = lane}, [&] { ran_on = threads::currentRole(); }));
        }));
        EXPECT_EQ(ran_on, role);
    };
    check_lane(JobLane::MAIN, ThreadRole::MAIN);
    std::jthread([&] {
        threads::setCurrent(ThreadRole::RENDER, "render");
        check_lane(JobLane::RENDER, ThreadRole::RENDER);
    }).join();
}

TEST(Jobs, ShutdownDropsWhatHasNotStarted) {
    const auto value = std::make_shared<int>(1);
    std::atomic<int> ran = 0;
    std::vector<JobHnd> dropped;
    {
        const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
        dropped.push_back(Jobs::i().run({.lane = JobLane::RENDER}, [&ran, value] { ++ran; }));
        dropped.push_back(Jobs::i().run({.prio = JobPrio::BACKGROUND, .after = {dropped[0]}}, [&ran, value] { ++ran; }));
        dropped.push_back(Jobs::i().run({.prio = JobPrio::BACKGROUND, .lane = JobLane::MAIN, .after = {dropped[1]}}, [&ran, value] { ++ran; }));
    }
    EXPECT_EQ(ran, 0);
    EXPECT_EQ(value.use_count(), 1);
    EXPECT_TRUE(std::ranges::all_of(dropped, [](const auto& hnd) { return hnd.done(); })) << "nobody waits for them forever";
}

/// It looks for something again and again, and nobody tells it to stop.
TEST(Jobs, ShutdownEndsAJobThatStartsItselfAgain) {
    constexpr int MANY = 1'000;
    std::atomic<int> after_stop = 0;
    std::function<void()> look;
    {
        const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
        look = [&] {
            {
                const std::scoped_lock lock(Jobs::i().mutex_);
                after_stop += Jobs::i().stop_ ? 1 : 0;
            }
            if (after_stop < MANY) {
                Jobs::i().run({}, look);
            }
        };
        Jobs::i().run({}, look);
    }
    EXPECT_LT(after_stop, MANY);
}

TEST(Jobs, ShutdownDoesNotHangWhenAJobWaitsForALane) {
    Gate started;
    std::atomic<bool> ran = false;
    {
        const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
        (void)Jobs::i().run({}, [&] {
            const auto job = Jobs::i().run({.lane = JobLane::MAIN}, [&] { ran = true; });
            started.open();
            Jobs::i().wait(job);
        });
        started.pass();
    }
    EXPECT_FALSE(ran);
}

TEST(Jobs, GoesOnWithoutThreadsAfterItHasStopped) {
    Gate started;
    std::atomic<bool> has_finished = false;
    int has_run = 0;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 1}};
    (void)Jobs::i().run({}, [&] {
        started.open();
        Jobs::i().wait(Jobs::i().run({.lane = JobLane::RENDER}, [] {}));  // Nobody runs it any more.
        has_finished = true;
    });
    started.pass();
    const auto dropped = Jobs::i().run({.prio = JobPrio::BACKGROUND}, [] { ADD_FAILURE() << "nobody waits for it"; });
    for (const auto prio : {JobPrio::NORMAL, JobPrio::FRAME}) {
        Jobs::i().run({.prio = prio}, [&] { ++has_run; });
    }

    Jobs::i().stop();
    EXPECT_TRUE(has_finished);
    EXPECT_TRUE(dropped.done());
    EXPECT_EQ(has_run, 2) << "somebody may be about to wait for them";

    int later = 0;
    EXPECT_TRUE(Jobs::i().run({}, [&] { ++later; }).done()) << "Who starts it does the work";
    Jobs::i().parallelFor("test", 10, 1, [&](usize, usize) { ++later; });
    EXPECT_EQ(later, 11);
    Jobs::i().wait(Jobs::i().run({.lane = JobLane::RENDER}, [] {}));  // Nobody runs it, so this must not sleep.
}

TEST(Jobs, WithoutThreadsTheOrderIsAlwaysTheSame) {
    Order order;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0}};
    (void)Jobs::i().run({.prio = JobPrio::BACKGROUND}, [&] {
        order.add(1);
        (void)Jobs::i().run({.prio = JobPrio::BACKGROUND}, [&] { order.add(4); });
        (void)Jobs::i().run({.prio = JobPrio::FRAME}, [&] { order.add(2); });
        (void)Jobs::i().run({}, [&] { order.add(3); });
    });
    EXPECT_EQ(order.ids(), (std::vector<int>{1, 2, 3, 4})) << "all of it before run() returns";
}

TEST(Jobs, ShufflingFindsAMissingAfter) {
    const auto wrong_orders = [](bool with_after) {
        int wrong = 0;
        for (u64 seed = 1; seed <= 50; ++seed) {
            const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0, .shuffle = seed}};
            bool written = false;
            const auto write = Jobs::i().run({}, [&] { written = true; });
            const auto read = Jobs::i().run({.after = {with_after ? write : JobHnd{}}}, [&] { wrong += written ? 0 : 1; });
            EXPECT_FALSE(write.done()) << "they start late";
            Jobs::i().wait(read);
            Jobs::i().wait(write);
        }
        return wrong;
    };
    EXPECT_EQ(wrong_orders(true), 0);
    EXPECT_GT(wrong_orders(false), 10);
}

TEST(Jobs, ShufflingMixesThePartsOfALoop) {
    std::vector<usize> order;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0, .shuffle = 1}};
    Jobs::i().parallelFor("test", 20, 1, [&](usize begin, usize) { order.push_back(begin); });
    EXPECT_FALSE(std::ranges::is_sorted(order));
}

TEST(Jobs, ShuffledGraphStillWorks) {
    for (u64 seed = 1; seed <= 5; ++seed) {
        const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0, .shuffle = seed}};
        EXPECT_EQ(runRandomGraph(seed), 0);
    }
}

TEST_P(JobsTest, WaitingJobsDoNotBlockEachOther) {
    // The second system needs the first, and both wait for a part of their own.
    for (int frame = 0; frame < 200; ++frame) {
        const auto physics = Jobs::i().run({.prio = JobPrio::FRAME}, [] { Jobs::i().wait(Jobs::i().run({.prio = JobPrio::FRAME}, [] {})); });
        const auto animation =
            Jobs::i().run({.prio = JobPrio::FRAME}, [physics] { Jobs::i().wait(Jobs::i().run({.prio = JobPrio::FRAME, .after = {physics}}, [] {})); });
        Jobs::i().wait(animation);
    }
}

TEST(Jobs, AWaitingJobRunsOnlyWhatItNeeds) {
    bool waiting = false;
    bool on_top = false;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0}};
    (void)Jobs::i().run({}, [&] {
        (void)Jobs::i().run({.prio = JobPrio::FRAME}, [&] { on_top = waiting; });
        const auto needed = Jobs::i().run({}, [] {});
        waiting = true;
        Jobs::i().wait(needed);
        waiting = false;
    });
    EXPECT_FALSE(on_top) << "it may wait for the job below it, and then both are stuck";
}

TEST(Jobs, WaitingLeavesTheRestOfTheLaneAlone) {
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0, .shuffle = 1}};  // Nothing starts before somebody waits.
    const auto next_update = Jobs::i().run({.lane = JobLane::MAIN}, [] {});
    Jobs::i().wait(Jobs::i().run({}, [] {}));
    EXPECT_FALSE(next_update.done());
}

TEST(Jobs, LoadingStaysInTheBackground) {
    Gate started;
    Gate gate;
    std::atomic<int> on_main = 0;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 2}};
    const auto blocked = Jobs::i().run({.prio = JobPrio::FRAME}, [&] {
        started.open();
        gate.pass();
    });
    started.pass();
    (void)Jobs::i().run({.prio = JobPrio::BACKGROUND}, [&] {
        const auto load = [&] {
            on_main += threads::currentRole() == ThreadRole::MAIN ? 1 : 0;
            std::this_thread::sleep_for(5ms);
        };
        const auto a = Jobs::i().run({.prio = JobPrio::BACKGROUND}, load);
        const auto b = Jobs::i().run({.prio = JobPrio::BACKGROUND}, load);
        Jobs::i().wait(Jobs::i().run({.prio = JobPrio::BACKGROUND, .after = {a, b}}, [] {}));
        gate.open();
    });
    Jobs::i().wait(blocked);
    EXPECT_EQ(on_main, 0);
}

TEST(Jobs, ACircleIsReported) {
    const auto circle = [] {
        const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0, .shuffle = 1}};
        JobHnd b;
        const auto a = Jobs::i().run({.name = "a"}, [&] { Jobs::i().wait(b); });
        b = Jobs::i().run({.name = "b", .after = {a}}, [] {});
        Jobs::i().wait(a);
    };
    EXPECT_DEATH(circle(), "jobs wait for each other");
}

TEST_P(JobsTest, ParallelForTakesAnyGrain) {
    usize visited = 0;
    Jobs::i().parallelFor("test", 10, max<usize>(), [&](usize begin, usize end) { visited += end - begin; });
    EXPECT_EQ(visited, 10U);
}
