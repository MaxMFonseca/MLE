#include <array>
#include <atomic>
#include <thread>
#include <vector>

#include "GpuTest.h"
#include "mle/core/Paths.h"
#include "mle/utils/File.h"

TEST(Lifetime, AnotherThreadDestroysWhatFramesUse) {
    auto& gpu = Gpu::i();
    const auto target = unwrap(gpu.create(BufferCI{.name = "Target", .size = 100'000}));
    runFrames();
    const u64 before = gpu.memory().used;
    for (u32 i = 0; i < 200; ++i) {
        auto buffer = unwrap(gpu.create(BufferCI{.name = "Buffer", .size = 100'000}));
        auto image = unwrap(gpu.create(ImageCI{.name = "Image", .format = Fmt::RGBA8, .extent = {64, 64}, .use = ImageUseFlagBits::TARGET}));
        std::jthread destroyer;
        runFrame([&](GpuFrame& frame) {
            copy(frame.cmd(), buffer->vk(), 0, target->vk(), 0, 100'000);
            barrier(frame.cmd());
            clear(frame.cmd(), *image);
            // Some are gone before the frame ends, and some while the card runs it.
            destroyer = std::jthread([buffer = std::move(buffer), image = std::move(image)]() mutable {
                buffer.reset();
                image.reset();
            });
        });
    }
    runFrames();
    EXPECT_EQ(gpu.memory().used, before);
}

TEST(Lifetime, RetiredThingsWaitForTheFramesThatCanUseThem) {
    std::vector<int> gone;
    runFrame([&](GpuFrame&) {
        Gpu::i().retire([&] { gone.push_back(1); });
        Gpu::i().retire([&] {
            gone.push_back(2);
            Gpu::i().retire([&] { gone.push_back(3); });
        });
    });
    for (u32 i = 1; i < FRAMES_IN_FLIGHT; ++i) {
        runFrame([&](GpuFrame&) { EXPECT_TRUE(gone.empty()); });
    }
    runFrame([&](GpuFrame&) { EXPECT_EQ(gone, (std::vector{1, 2})); });
    runFrames();
    EXPECT_EQ(gone, (std::vector{1, 2, 3}));
}

// Another thread can submit work while the frame is on its way to the card, and then drop what the work uses.
TEST(Lifetime, WhatIsRetiredDuringTheSubmitBelongsToTheNextFrame) {
    auto& gpu = Gpu::i();
    bool gone = false;
    {
        const OnSubmit retire{[&](const vk::SubmitInfo2&) {
            gpu.retire([&gone] { gone = true; });
            return vk::Result::eSuccess;
        }};
        runFrame([](GpuFrame&) {});
    }
    for (u32 i = 0; i < FRAMES_IN_FLIGHT; ++i) {
        runFrame([&](GpuFrame&) { EXPECT_FALSE(gone); });
    }
    runFrame([&](GpuFrame&) { EXPECT_TRUE(gone); });
}

TEST(Lifetime, ThreadsRetireAtTheSameTime) {
    constexpr u32 EACH = 20'000;
    auto& gpu = Gpu::i();
    std::atomic<u32> gone = 0;
    {
        std::array<std::jthread, 4> threads;
        for (auto& thread : threads) {
            thread = std::jthread([&] {
                for (u32 i = 0; i < EACH; ++i) {
                    gpu.retire([&gone] { ++gone; });
                }
            });
        }
        for (u32 i = 0; i < 50; ++i) {
            runFrame([](GpuFrame&) {});
        }
    }
    runFrames();
    EXPECT_EQ(gone, 4 * EACH);
}

TEST(LifetimeDeathTest, NamesWhatIsLeftAtTheEnd) {
    const auto leave = [] {
        const WithoutGpu stopped;
        BufferHnd goblin;
        const ServiceScope<Gpu> scope{Gpu::CI{.headless = true}};
        goblin = unwrap(Gpu::i().create(BufferCI{.name = "Mesh.Goblin", .size = 10}));
    };
    if (!IS_DEBUG_BUILD) {
        leave();  // No reason to end the game of a player with a crash.
        return;
    }
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const auto& dir = Paths::i().crashes();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    EXPECT_DEATH(leave(), "Crash report");
    const auto reports = unwrap(getEntriesInDirectory(dir));
    ASSERT_FALSE(reports.empty());
    EXPECT_TRUE(unwrap(readFileString(reports.front())).contains("Mesh.Goblin"));
}
