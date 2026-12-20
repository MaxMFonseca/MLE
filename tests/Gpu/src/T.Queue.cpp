#include <array>
#include <numeric>
#include <set>
#include <thread>
#include <vector>

#include "GpuTest.h"

TEST(Queue, WaitingTooLongIsAnError) {
    auto& gpu = Gpu::i();
    Brake brake;
    const auto stop = brake.wait();
    const auto point = unwrap(gpu.queue().submit({.wait = {&stop, 1}}));

    EXPECT_FALSE(gpu.done(point));
    const auto res = gpu.wait(point, 5ms);
    EXPECT_EQ(res, Result::TIMEOUT);
    EXPECT_TRUE(isError(res));
    EXPECT_EQ(gpu.wait(point, 0ns), Result::TIMEOUT);
    EXPECT_FALSE(gpu.done(point));

    brake.release();
    EXPECT_EQ(gpu.wait(point), Result::OK);
    EXPECT_TRUE(gpu.done(point));
    EXPECT_EQ(gpu.wait(point, 0ns), Result::OK);
}

TEST(Queue, CommandBuffersComeBackWhenTheirWorkIsDone) {
    auto& gpu = Gpu::i();
    Brake brake;
    const auto stop = brake.wait();
    const auto running = gpu.queue().begin("Running");
    const auto point = unwrap(gpu.queue().submit({.cmds = {&running, 1}, .wait = {&stop, 1}}));
    EXPECT_TRUE(isError(gpu.wait(point, 1ms)));
    const auto other = gpu.queue().begin("Other");
    EXPECT_NE(other, running);
    brake.release();
    check(gpu.wait(unwrap(gpu.queue().submit({.cmds = {&other, 1}}))));

    std::set<vk::CommandBuffer> all;
    for (u32 i = 0; i < 100; ++i) {
        const auto cmd = gpu.queue().begin("Short");
        all.insert(cmd);
        check(gpu.wait(unwrap(gpu.queue().submit({.cmds = {&cmd, 1}}))));
    }
    EXPECT_EQ(all.size(), 1U);
}

TEST(Queue, ThreadsSubmitAtTheSameTime) {
    constexpr usize THREADS = 4;
    constexpr usize EACH = 200;
    auto& gpu = Gpu::i();
    const auto buffer = unwrap(gpu.create(BufferCI{.name = "Numbers", .size = THREADS * EACH * sizeof(u32)}));
    {
        std::array<std::jthread, THREADS> threads;
        for (usize i = 0; i < THREADS; ++i) {
            threads.at(i) = std::jthread([&, i] {
                for (usize j = i * EACH; j < (i + 1) * EACH; ++j) {
                    const auto cmd = gpu.queue().begin("Number");
                    cmd.fillBuffer(buffer->vk(), j * sizeof(u32), sizeof(u32), as<u32>(j));
                    barrier(cmd);
                    (void)unwrap(gpu.queue().submit({.cmds = {&cmd, 1}}));
                }
            });
        }
    }
    std::vector<u32> expected(THREADS * EACH);
    std::iota(expected.begin(), expected.end(), 0U);
    expectBytes(*buffer, toBytes(expected));
}
