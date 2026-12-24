#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <latch>
#include <memory>
#include <thread>
#include <vector>

#include "../utils/Utils.h"
#include "mle/core/ThreadPool.h"

using mle::ThreadPool;

namespace {
/// Starts the pool for these tests only. MLE_SINGLETON services keep their state between tests.
class ThreadPoolTest : public ::testing::Test {
  protected:
    static constexpr usize THREADS = 4;

    void SetUp() override { ThreadPool::i().init(THREADS); }
    void TearDown() override { ThreadPool::i().shutdown(); }
};
}  // namespace

TEST_F(ThreadPoolTest, SubmitReturnsFuture) {
    auto fut = ThreadPool::i().submit([] { return 42; });
    EXPECT_EQ(fut.get(), 42);
}

TEST_F(ThreadPoolTest, SubmitWithCallbackWorks) {
    std::latch done(1);
    std::atomic<int> seen{0};

    ThreadPool::i().submitWithCallback([] { return 123; },
                                       [&](int v) {
                                           EXPECT_EQ(v, 123);
                                           seen.store(v, std::memory_order_relaxed);
                                           done.count_down();
                                       });

    done.wait();
    EXPECT_EQ(seen.load(std::memory_order_relaxed), 123);
}

TEST_F(ThreadPoolTest, SubmitWithCallbackVoid) {
    std::latch done(1);
    std::atomic<bool> called{false};

    ThreadPool::i().submitWithCallback([&] { called.store(true, std::memory_order_relaxed); },
                                       [&] {
                                           EXPECT_TRUE(called.load(std::memory_order_relaxed));
                                           done.count_down();
                                       });

    done.wait();
    EXPECT_TRUE(called.load(std::memory_order_relaxed));
}

TEST_F(ThreadPoolTest, StressTestRapidEnqueueAndSubmit) {
    constexpr int N = 500;
    std::atomic<int> counter{0};
    std::latch done(N + N);
    std::vector<std::future<void>> futs;
    futs.reserve(N);

    for (int i = 0; i < N; ++i) {
        ThreadPool::i().enqueue([&] {
            counter.fetch_add(1, std::memory_order_relaxed);
            done.count_down();
        });
        futs.push_back(ThreadPool::i().submit([&] {
            counter.fetch_add(1, std::memory_order_relaxed);
            done.count_down();
        }));
    }

    for (auto& f : futs) {
        f.get();
    }
    done.wait();
    EXPECT_EQ(counter.load(std::memory_order_relaxed), N * 2);
}

TEST_F(ThreadPoolTest, ReturnsMoveOnlyType) {
    auto fut = ThreadPool::i().submit([] {
        auto up = std::make_unique<int>(7);
        return up;  // move-only return
    });
    std::unique_ptr<int> got = fut.get();
    ASSERT_TRUE(got);
    EXPECT_EQ(*got, 7);
}

TEST_F(ThreadPoolTest, CallbackReceivesMoveOnlyType) {
    std::latch done(1);
    std::atomic<int> seen{0};

    ThreadPool::i().submitWithCallback(
        [] {
            auto up = std::make_unique<int>(1234);
            return up;  // move-only result
        },
        [&](std::unique_ptr<int> v) {
            ASSERT_TRUE(v);
            seen.store(*v, std::memory_order_relaxed);
            done.count_down();
        });

    done.wait();
    EXPECT_EQ(seen.load(std::memory_order_relaxed), 1234);
}

TEST_F(ThreadPoolTest, EnqueueAcceptsMoveOnlyCallable) {
    std::latch done(1);
    // Capture a unique_ptr by move into a lambda => move-only closure.
    auto payload = std::make_unique<int>(99);
    ThreadPool::i().enqueue([p = std::move(payload), &done]() mutable {
        ASSERT_TRUE(p);
        *p = *p + 1;  // just to touch it
        done.count_down();
    });
    done.wait();
    SUCCEED();  // If it compiled and ran, enqueue supports move-only callables.
}

TEST_F(ThreadPoolTest, TasksCanSubmitMoreTasks) {
    constexpr int OUTER = 50;
    std::atomic<int> counter{0};
    std::latch done(as<isize>(OUTER * 2));

    for (int i = 0; i < OUTER; ++i) {
        ThreadPool::i().enqueue([&] {
            counter.fetch_add(1, std::memory_order_relaxed);
            done.count_down();
            // Submit another task from within a worker:
            ThreadPool::i().enqueue([&] {
                counter.fetch_add(1, std::memory_order_relaxed);
                done.count_down();
            });
        });
    }

    done.wait();
    EXPECT_EQ(counter.load(std::memory_order_relaxed), OUTER * 2);
}

TEST_F(ThreadPoolTest, EveryWorkerRunsAtTheSameTime) {
    std::atomic<usize> running{0};
    std::vector<std::future<bool>> futs;
    futs.reserve(THREADS);

    // Each task waits for all the others, so this passes only if no worker is missing.
    for (usize i = 0; i < THREADS; ++i) {
        futs.push_back(ThreadPool::i().submit([&] {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            running.fetch_add(1);
            while (running.load() < THREADS) {
                if (std::chrono::steady_clock::now() > deadline) {
                    return false;
                }
                std::this_thread::yield();
            }
            return true;
        }));
    }

    for (auto& f : futs) {
        EXPECT_TRUE(f.get());
    }
}

TEST_F(ThreadPoolTest, ManyCallbacksDoNotLoseAny) {
    constexpr int N = 1000;
    std::latch done(N);
    std::atomic<int> seen{0};

    for (int i = 0; i < N; ++i) {
        ThreadPool::i().submitWithCallback([i] { return i; },
                                           [&](int v) {
                                               (void)v;  // value not important; just count completion
                                               seen.fetch_add(1, std::memory_order_relaxed);
                                               done.count_down();
                                           });
    }

    done.wait();
    EXPECT_EQ(seen.load(std::memory_order_relaxed), N);
}

TEST_F(ThreadPoolTest, SubmitChainedByCallerIsSafe) {
    // Caller chains futures sequentially to ensure no hidden deadlocks:
    auto f1 = ThreadPool::i().submit([] { return 2; });
    auto f2 = ThreadPool::i().submit([&] { return f1.get() * 3; });  // get() on caller, not worker
    auto f3 = ThreadPool::i().submit([&] { return f2.get() + 4; });
    EXPECT_EQ(f3.get(), (2 * 3) + 4);
}
