#include <algorithm>
#include <numeric>
#include <set>
#include <vector>

#include "GpuTest.h"
#include "mle/core/Allocations.h"
#include "mle/gpu/Readback.h"

// Shaders cannot read it here, so the card copies it.
TEST(Frame, MemoryGrowsWithoutDisturbingWhatIsInIt) {
    auto& gpu = Gpu::i();
    const std::vector<u64> sizes = {100, 3'000'000, 1, 2'000'000, 50'000'000, 7, 1'000'000};
    u64 all = 0;
    for (const auto size : sizes) {
        all += size;
    }
    const auto seen = unwrap(gpu.create(BufferCI{.name = "Seen", .size = all}));

    runFrame([&](GpuFrame& frame) {
        std::vector<FrameData<u8>> parts;
        parts.reserve(sizes.size());
        for (const auto size : sizes) {
            parts.push_back(frame.alloc<u8>(size));
        }
        // Written after all the growing, so the first ones have to be good until the end.
        u64 offset = 0;
        for (usize i = 0; i < sizes.size(); ++i) {
            std::ranges::copy(testBytes(i, sizes[i]), parts[i].cpu);
            copy(frame.cmd(), parts[i].buffer, parts[i].offset, seen->vk(), offset, sizes[i]);
            offset += sizes[i];
        }
    });

    u64 offset = 0;
    for (usize i = 0; i < sizes.size(); ++i) {
        EXPECT_TRUE(same(unwrap(readback(*seen, offset, sizes[i])), testBytes(i, sizes[i]))) << i;
        offset += sizes[i];
    }
}

TEST(Frame, MemoryIsReusedOnlyAfterTheCardHasReadIt) {
    auto& gpu = Gpu::i();
    constexpr u32 FRAMES = 20;
    const auto seen = unwrap(gpu.create(BufferCI{.name = "Seen", .size = FRAMES * sizeof(u32)}));
    std::set<vk::Buffer> buffers;
    Brake brake;  // The first frames read nothing before all of them are written.
    const auto stop = brake.wait();
    for (u32 i = 0; i < FRAMES; ++i) {
        if (i == FRAMES_IN_FLIGHT) {
            brake.release();
        }
        const auto record = [&](GpuFrame& frame) {
            const auto number = frame.alloc<u32>();
            *number.cpu = i;
            (void)frame.alloc<u8>(1'000'000);  // Ten of them do not fit into one buffer, so each frame has to begin at its start again.
            buffers.insert(number.buffer);
            copy(frame.cmd(), number.buffer, number.offset, seen->vk(), i * sizeof(u32), sizeof(u32));
        };
        runFrame(record, {&stop, 1});
    }
    std::vector<u32> expected(FRAMES);
    std::iota(expected.begin(), expected.end(), 0U);
    expectBytes(*seen, toBytes(expected));
    EXPECT_EQ(buffers.size(), FRAMES_IN_FLIGHT);
}

TEST(Frame, AddressesFitForEveryKindOfData) {
    const auto alignment = Gpu::i().card().props.limits.minUniformBufferOffsetAlignment;
    runFrame([&](GpuFrame& frame) {
        for (u32 i = 0; i < 10; ++i) {
            const auto data = frame.alloc<u8>(i);
            EXPECT_EQ(data.gpu % alignment, 0U);
            EXPECT_EQ(data.offset % alignment, 0U);
        }
    });
}

TEST(Frame, TimeoutChangesNothing) {
    auto& gpu = Gpu::i();
    const auto bytes = testBytes(1, 1000);
    const auto target = unwrap(gpu.create(BufferCI{.name = "Target", .size = bytes.size()}));
    auto source = unwrap(gpu.upload(BufferCI{.name = "Source"}, toBytes(bytes)));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    runFrames();
    const u64 memory = gpu.memory().used;

    Brake brake;
    const auto stop = brake.wait();
    u64 number = 0;
    const auto record = [&](GpuFrame& frame) {
        barrier(frame.cmd());
        copy(frame.cmd(), source->vk(), 0, target->vk(), 0, bytes.size());
        number = frame.number();
    };
    for (u32 i = 0; i < FRAMES_IN_FLIGHT; ++i) {
        runFrame(record, {&stop, 1});
    }
    source.reset();
    for (u32 i = 0; i < 5; ++i) {
        const auto res = gpu.beginFrame(1ms);
        EXPECT_EQ(res, Result::TIMEOUT);
        EXPECT_TRUE(isError(res));
    }
    EXPECT_EQ(gpu.memory().used, memory);  // The source is still there.

    brake.release();
    runFrame([&](GpuFrame& frame) { EXPECT_EQ(frame.number(), number + 1); });
    expectBytes(*target, bytes);
    runFrames();
    EXPECT_LT(gpu.memory().used, memory);
}

TEST(Frame, SignalsWhenItIsDone) {
    auto& gpu = Gpu::i();
    const vk::SemaphoreTypeCreateInfo type{.semaphoreType = vk::SemaphoreType::eTimeline};
    const auto semaphore = unwrap(gpu.device().createSemaphore({.pNext = &type}));
    const vk::SemaphoreSubmitInfo signal{.semaphore = semaphore, .value = 1, .stageMask = vk::PipelineStageFlagBits2::eAllCommands};
    check(gpu.beginFrame(FOREVER));
    check(gpu.wait(unwrap(gpu.endFrame({}, {&signal, 1})), FOREVER));
    EXPECT_EQ(unwrap(gpu.device().getSemaphoreCounterValue(semaphore)), 1U);
    gpu.device().destroySemaphore(semaphore);
}

TEST(Frame, NeedsNoNewMemoryEveryTime) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "Only debug builds count.";
    }
    const WithoutGpu stopped;  // The validation layer needs a lot.
    const ServiceScope<Gpu> scope{Gpu::CI{.headless = true, .validation = Validation::OFF}};
    const auto record = [](GpuFrame& frame) { *frame.alloc<u32>().cpu = 1; };
    {
        const Brake brake;  // So every frame in flight has its own things.
        const auto stop = brake.wait();
        for (u32 i = 0; i < FRAMES_IN_FLIGHT; ++i) {
            runFrame(record, {&stop, 1});
        }
    }
    runFrames();
    const u32 before = threadAllocations();
    for (u32 i = 0; i < 100; ++i) {
        runFrame(record);
    }
    EXPECT_EQ(threadAllocations(), before);
}
