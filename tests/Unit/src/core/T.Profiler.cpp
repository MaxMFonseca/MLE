#include <algorithm>
#include <array>
#include <chrono>
#include <thread>

#include "TestUtils.h"
#include "mle/core/Allocations.h"
#include "mle/core/Console.h"
#include "mle/core/Profiler.h"
#include "mle/utils/File.h"

using namespace std::chrono_literals;

namespace {
/// Scopes with exact times go into a track of its own, so no test depends on how fast the machine is.
class ProfilerTest : public ::testing::Test {
  protected:
    TempDir dir_;
    ServiceScope<Profiler> profiler_{dir_.path()};
    std::shared_ptr<PerfTrack> gpu_ = PerfTrack::create(ThreadRole::RENDER, "GPU");
    PerfClock::time_point now_{1h};

    void begin(std::string_view name, u32 allocations = 0) { gpu_->begin(Profiler::scopeId(name), now_, allocations); }
    void end(u32 allocations = 0) { gpu_->end(now_, allocations); }
    void scope(std::string_view name, PerfClock::duration time) {
        begin(name);
        now_ += time;
        end();
    }

    [[nodiscard]] static std::vector<Profiler::Row> rowsOf(std::string_view thread) {
        for (auto& t : Profiler::i().rows()) {
            if (t.name == thread) {
                return t.rows;
            }
        }
        return {};
    }
};
}  // namespace

TEST_F(ProfilerTest, MakesATree) {
    for (int frame = 0; frame < 10; ++frame) {
        begin("Frame", 100);
        scope("Shadows", 1ms);
        scope("Light", 2ms);
        scope("Light", 3ms);
        begin("Post", 110);
        scope("Bloom", 4ms);
        end(115);
        now_ += 1ms;
        end(120);
        now_ += 5ms;  // Between frames
    }
    Profiler::i().collect();

    const auto rows = rowsOf("GPU");
    ASSERT_EQ(rows.size(), 5U);
    const auto expect_row = [&](usize i, std::string_view name, usize depth, f32 ms, f32 calls, f32 allocations) {
        EXPECT_EQ(rows[i].name, name);
        EXPECT_EQ(rows[i].depth, depth);
        EXPECT_NEAR(rows[i].avg_ms, ms, 1e-4F);
        EXPECT_NEAR(rows[i].worst_ms, ms, 1e-4F);
        EXPECT_NEAR(rows[i].calls, calls, 1e-4F);
        EXPECT_NEAR(rows[i].allocations, allocations, 1e-4F);
        EXPECT_EQ(rows[i].runs, 10U);
        EXPECT_NEAR(rows[i].total_ms, ms * 10, 1e-3F);
    };
    expect_row(0, "Frame", 0, 11, 1, 20);
    expect_row(1, "Shadows", 1, 1, 1, 0);
    expect_row(2, "Light", 1, 5, 2, 0);
    expect_row(3, "Post", 1, 4, 1, 5);
    expect_row(4, "Bloom", 2, 4, 1, 0);
}

TEST_F(ProfilerTest, FindsTheRareSlowFrame) {
    for (usize i = 0; i < Profiler::HISTORY; ++i) {
        scope("Frame", i == 7 ? 100ms : 1ms);
    }
    Profiler::i().collect();
    const auto row = rowsOf("GPU").at(0);
    EXPECT_FLOAT_EQ(row.worst_ms, 100);
    EXPECT_FLOAT_EQ(row.p99_ms, 1);
    EXPECT_NEAR(row.avg_ms, (119.0F + 100.0F) / 120.0F, 1e-3F);

    // It is forgotten after a while, except in the total.
    for (usize i = 0; i < Profiler::HISTORY; ++i) {
        scope("Frame", 1ms);
    }
    Profiler::i().collect();
    EXPECT_FLOAT_EQ(rowsOf("GPU").at(0).worst_ms, 1);
    EXPECT_NEAR(rowsOf("GPU").at(0).total_ms, 339, 1e-3);
}

TEST_F(ProfilerTest, CountsFramesInWhichAScopeDidNotRun) {
    for (int i = 0; i < 4; ++i) {
        begin("Frame");
        if (i == 2) {
            scope("Rare", 8ms);
        }
        end();
    }
    Profiler::i().collect();
    EXPECT_FLOAT_EQ(rowsOf("GPU").at(1).avg_ms, 2);
    EXPECT_FLOAT_EQ(rowsOf("GPU").at(1).calls, 0.25F);
}

TEST_F(ProfilerTest, WaitsForTheEndOfTheOutermostScope) {
    begin("Frame");
    scope("Part", 1ms);
    Profiler::i().collect();
    EXPECT_TRUE(rowsOf("GPU").empty()) << "a half frame would be a wrong number";
    now_ += 1ms;
    end();
    Profiler::i().collect();
    EXPECT_FLOAT_EQ(rowsOf("GPU").at(0).avg_ms, 2);
}

TEST_F(ProfilerTest, HistoryIsInOrder) {
    for (int i = 1; i <= 130; ++i) {
        scope("Frame", i * 1ms);
    }
    Profiler::i().collect();
    const auto history = Profiler::i().history("GPU", "Frame");
    ASSERT_EQ(history.size(), Profiler::HISTORY);
    EXPECT_FLOAT_EQ(history.front(), 11);
    EXPECT_FLOAT_EQ(history.back(), 130);
    EXPECT_TRUE(std::ranges::is_sorted(history));
    EXPECT_FLOAT_EQ(rowsOf("GPU").at(0).p99_ms, 129) << "99 of 100 frames are not slower";
    EXPECT_TRUE(Profiler::i().history("nobody", "Frame").empty());
}

TEST_F(ProfilerTest, TooMuchLosesWholeScopesOnly) {
    // Nobody collects, so the queue runs full in the middle of a frame.
    for (int frame = 0; frame < 3000; ++frame) {
        begin("Frame");
        begin("Outer");
        scope("Inner", 1ms);
        end();
        end();
    }
    EXPECT_GT(gpu_->lost_, 0U);
    Profiler::i().collect();
    EXPECT_EQ(gpu_->lost_, 0U) << "the log has told it";
    const auto full = rowsOf("GPU");
    ASSERT_EQ(full.size(), 3U);
    EXPECT_EQ(full[1].depth, 1U);
    EXPECT_EQ(full[2].depth, 2U);
    EXPECT_FLOAT_EQ(full[0].worst_ms, 1) << "no frame got mixed up with the next one";

    // And it works again afterwards.
    const auto runs = full[0].runs;
    scope("Frame", 1ms);
    Profiler::i().collect();
    EXPECT_EQ(rowsOf("GPU").at(0).runs, runs + 1);
}

TEST_F(ProfilerTest, ThreadsMeasureTheirOwn) {
    const auto work = [](const std::string& name) {
        threads::setCurrent(ThreadRole::WORKER, name);
        for (int i = 0; i < 5; ++i) {
            MLE_PERF_SCOPE("Job");
        }
    };
    {
        const std::jthread a(work, "worker 0");
        const std::jthread b(work, "worker 1");
        MLE_PERF_SCOPE("Main");
    }
    Profiler::i().collect();
    // Both threads are gone, but what they measured is not.
    const auto workers = rowsOf("workers");
    ASSERT_EQ(workers.size(), 1U);
    EXPECT_EQ(workers[0].name, "Job");
    EXPECT_EQ(workers[0].runs, 10U);
    EXPECT_EQ(rowsOf("main").at(0).name, "Main");
}

TEST_F(ProfilerTest, WritesACapture) {
    ASSERT_EQ(Console::i().run("perf.capture 2"), Result::OK);
    for (int i = 0; i < 3; ++i) {
        scope("Pass", 1500us);  // Only the main thread counts the frames
    }
    Profiler::i().collect();
    for (int i = 0; i < 3; ++i) {
        MLE_PERF_SCOPE("Frame");
        {
            MLE_PERF_SCOPE("Update");
        }
    }
    {
        const auto load = [] { MLE_PERF_SCOPE("Load \"C:\\hero.png\""); };
        const std::jthread a(load);
        const std::jthread b(load);
    }
    Profiler::i().collect();

    const auto files = getEntriesInDirectory(dir_.path()).value_or(std::vector<Path>{});
    ASSERT_EQ(files.size(), 1U);
    const auto text = readFileString(files[0]).value_or("");
    const auto count = [&](std::string_view what) {
        usize n = 0;
        for (auto at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
            ++n;
        }
        return n;
    };
    EXPECT_TRUE(text.starts_with("{\"traceEvents\":["));
    EXPECT_TRUE(text.ends_with("}\n]}\n")) << "JSON allows no comma at the end";
    EXPECT_EQ(count("\"name\":\"Frame\""), 2U);
    EXPECT_EQ(count("\"name\":\"Update\""), 2U);
    EXPECT_EQ(count("\"name\":\"Pass\""), 3U);
    EXPECT_EQ(count(R"("name":"Load \"C:\\hero.png\"")"), 2U);
    EXPECT_EQ(count("\"ph\":\"B\""), 9U);
    EXPECT_EQ(count("\"ph\":\"E\""), 9U);
    EXPECT_EQ(count("\"thread_name\""), 4U) << "two threads can have the same name";
    EXPECT_EQ(count("\"ts\":3600001500.000}"), 2U) << "microseconds: where the first pass ends and the second begins";
}

TEST_F(ProfilerTest, ForgetsThreadsThatAreGone) {
    const std::weak_ptr<PerfTrack> track = PerfTrack::create(ThreadRole::OTHER, "gone");
    Profiler::i().collect();
    EXPECT_TRUE(track.expired());
}

TEST(Profiler, StopsInTheMiddleOfACapture) {
    const TempDir dir;
    for (const bool measured : {false, true}) {
        {
            const ServiceScope<Profiler> profiler{dir.path()};
            Profiler::i().capture(100);
            if (measured) {
                MLE_PERF_SCOPE("Frame");
            }
        }
        const auto files = getEntriesInDirectory(dir.path()).value_or(std::vector<Path>{});
        EXPECT_EQ(files.size(), measured ? 1U : 0U);
    }
}

TEST(Profiler, DoesNothingWhileItIsNotRunning) {
    const Profiler::Scoped scope{Profiler::scopeId("Nobody listens")};
    EXPECT_EQ(scope.track_, nullptr);
}

TEST(Profiler, IgnoresTheEndOfWhatBeganBeforeIt) {
    const TempDir dir;
    const auto track = PerfTrack::create(ThreadRole::OTHER, "test");
    track->begin(Profiler::scopeId("Before"), {});
    const ServiceScope<Profiler> profiler{dir.path()};
    track->end({});
    track->begin(Profiler::scopeId("After"), {});
    track->end({});
    Profiler::i().collect();
    const auto threads = Profiler::i().rows();
    ASSERT_EQ(threads.size(), 1U);
    ASSERT_EQ(threads[0].rows.size(), 1U);
    EXPECT_EQ(threads[0].rows[0].name, "After");
}

TEST(Profiler, StartsAgainWithoutOldNumbers) {
    const TempDir dir;
    for (int i = 0; i < 2; ++i) {
        const ServiceScope<Profiler> profiler{dir.path()};
        {
            MLE_PERF_SCOPE("Once");
        }
        Profiler::i().collect();
        const auto threads = Profiler::i().rows();
        ASSERT_EQ(threads.size(), 1U);
        EXPECT_EQ(threads[0].rows.at(0).runs, 1U);
    }
}

TEST(Allocations, AreCountedPerThread) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "only in debug builds without sanitizers";
    }
    struct alignas(64) CacheLine {
        int v = 0;
    };
    [[maybe_unused]] static const void* volatile seen = nullptr;  // The optimiser removes memory that nobody looks at.
    const u32 before = threadAllocations();
    const auto text = std::make_unique<std::string>("long enough to need memory of its own, not only a short one");
    seen = text->data();
    const auto line = std::make_unique<CacheLine>();
    seen = line.get();
    EXPECT_EQ(threadAllocations() - before, 3U);

    std::array<void*, 10> blocks{};
    for (auto& block : blocks) {
        block = operator new(64, std::align_val_t{256});
        EXPECT_EQ(rAs<std::uintptr_t>(block) % 256, 0U);
    }
    for (auto* block : blocks) {
        operator delete(block, std::align_val_t{256});
    }

    std::jthread([] {
        const std::vector<int> v(100, 1);
        seen = v.data();
        EXPECT_EQ(threadAllocations(), 1U) << "every thread starts at 0";
    }).join();
}
