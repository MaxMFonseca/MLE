#include <algorithm>
#include <array>
#include <mutex>
#include <ranges>
#include <thread>
#include <vector>

#include "GpuTest.h"
#include "mle/gpu/Readback.h"

namespace {
/// One of many uploads. Everything about it follows from its number.
struct Upload {
    static constexpr std::array FORMATS = {Fmt::RGBA8, Fmt::BC7_SRGB, Fmt::R16F, Fmt::D32F, Fmt::BC4, Fmt::RGBA32F, Fmt::R8};

    explicit Upload(u64 number) :
        number(number) {
        if (number % 3 == 0) {
            ci.format = FORMATS.at(number / 3 % FORMATS.size());
            ci.extent = {1 + (number * 37 % 500), 1 + (number * 91 % 700)};
            ci.mips = 1 + (as<u32>(number) % mipCount(ci.extent));
            ci.layers = 1 + (number / 3 % 2);
            ci.use = number % 5 == 0 && fmtInfo(ci.format).block_size == 1 ? ImageUseFlagBits::TARGET : ImageUseFlags{};
            image = unwrap(Gpu::i().upload(ci, testPixels(number, ci)));
        } else {
            // From 1 byte to 8 MB, with as many small ones as large ones.
            const u64 power = u64{1} << (number % 23U);
            const u64 size = power + (number * 7919 % power);
            buffer = unwrap(Gpu::i().upload(BufferCI{.name = fmt::format("Upload {}", number)}, toBytes(testBytes(number, size))));
        }
    }

    [[nodiscard]] bool ready() const { return image ? image->ready() : buffer->ready(); }
    [[nodiscard]] u64 size() const { return image ? imageBytes(ci.format, ci.extent, ci.mips, ci.layers) : buffer->size(); }
    void check() const {
        if (image) {
            expectPixels(*image, testPixels(number, ci));
        } else {
            expectBytes(*buffer, testBytes(number, buffer->size()));
        }
    }

    u64 number;
    ImageCI ci{.name = fmt::format("Upload {}", number)};
    ImageHnd image;
    BufferHnd buffer;
};
}  // namespace

// Together they are much larger than the ring, and some are larger alone.
TEST(Upload, ThousandFromFourThreadsArriveWhileFramesRun) {
    constexpr usize THREADS = 4;
    std::array<std::vector<Upload>, THREADS> uploads;
    {
        std::array<std::jthread, THREADS> threads;
        for (usize i = 0; i < THREADS; ++i) {
            threads.at(i) = std::jthread([&mine = uploads.at(i), i] {
                for (u64 number = i; number < 1000; number += THREADS) {
                    mine.emplace_back(number);
                }
            });
        }
        for (u32 i = 0; i < 300; ++i) {
            runFrame([](GpuFrame&) {});
        }
    }
    ASSERT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    runFrames();

    u64 size = 0;
    for (const auto& upload : uploads | std::views::join) {
        EXPECT_TRUE(upload.ready());
        upload.check();
        size += upload.size();
    }
    EXPECT_GT(size, 5 * Gpu::i().uploader_->ring_->size());
}

TEST(Upload, IsReadyOnlyAfterTheNextFrameBegins) {
    auto& gpu = Gpu::i();
    check(gpu.beginFrame());
    const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Late"}, Bytes(100)));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    EXPECT_FALSE(buffer->ready());
    (void)unwrap(gpu.endFrame());
    EXPECT_FALSE(buffer->ready());
    runFrame([&](GpuFrame&) { EXPECT_TRUE(buffer->ready()); });
}

TEST(Upload, PartsOnlyChangeTheirPlace) {
    auto& gpu = Gpu::i();
    auto bytes = toBytes(testBytes(1, 1000));
    const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Whole"}, bytes));
    const auto more = toBytes(testBytes(2, 33));
    ASSERT_TRUE(gpu.upload(*buffer, 7, more).has_value());
    std::ranges::copy(more, bytes.begin() + 7);
    ASSERT_TRUE(gpu.upload(*buffer, 999, Bytes{42}).has_value());
    bytes.back() = 42;
    expectBytes(*buffer, bytes);

    // The second column of the first mip: 3 blocks, down to the edge, where the last one is no whole block.
    const ImageCI ci{.name = "Blocks", .format = Fmt::BC7, .extent = {12, 10}, .mips = 2, .layers = 2};
    auto blocks = testPixels(3, ci);
    const auto image = unwrap(gpu.upload(ci, blocks));
    const auto column = toBytes(testBytes(4, 48));
    ASSERT_TRUE(gpu.upload(*image, {.mip = 0, .layer = 1, .offset = {4, 0}, .extent = {4, 10}}, column).has_value());
    const u64 layer = imageBytes(ci.format, ci.extent);
    for (usize y = 0; y < 3; ++y) {
        std::copy_n(column.begin() + as<isize>(y * 16), 16, blocks.begin() + as<isize>(layer + (y * 3 * 16) + 16));
    }
    expectPixels(*image, blocks);
}

// So they need no barrier, and a frame that runs meanwhile does not have to wait for them.
TEST(Upload, UnusedPartsGoOverTheQueueForUploads) {
    auto& gpu = Gpu::i();
    auto bytes = toBytes(testBytes(1, 1000));
    const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Whole"}, bytes));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    const auto submitted = [&](QueueId id) { return gpu.uploader_->submitted_points_.at(std::to_underlying(id)).value; };
    const u64 before = submitted(gpu.uploadQueue());
    const auto more = toBytes(testBytes(2, 300));
    const auto id = unwrap(gpu.uploadUnused(*buffer, 100, more));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    EXPECT_GT(submitted(gpu.uploadQueue()), before);
    EXPECT_FALSE(gpu.ready(id));
    runFrame([&](GpuFrame&) { EXPECT_TRUE(gpu.ready(id)); });
    std::ranges::copy(more, bytes.begin() + 100);
    expectBytes(*buffer, bytes);
    EXPECT_EQ(gpu.uploadUnused(*buffer, 900, Bytes(101)).error(), Result::INVALID_ARGUMENT);
}

// The card copies new things and parts of old ones in different queues, if it has them.
TEST(Upload, LastOneIntoTheSamePlaceWins) {
    auto& gpu = Gpu::i();
    std::vector<BufferHnd> buffers;
    std::vector<ImageHnd> images;
    const ImageCI ci{.name = "Image", .format = Fmt::RGBA8, .extent = {64, 64}};
    for (u32 i = 0; i < 50; ++i) {
        const auto& buffer = buffers.emplace_back(unwrap(gpu.upload(BufferCI{.name = "Buffer"}, Bytes(100'000, 1))));
        const auto& image = images.emplace_back(unwrap(gpu.upload(ci, Bytes(imageBytes(ci.format, ci.extent), 1))));
        for (u8 value = 2; value < 5; ++value) {
            ASSERT_TRUE(gpu.upload(*buffer, 0, Bytes(100'000, value)).has_value());
            ASSERT_TRUE(gpu.upload(*image, {.extent = ci.extent}, Bytes(imageBytes(ci.format, ci.extent), value)).has_value());
        }
    }
    for (usize i = 0; i < buffers.size(); ++i) {
        expectBytes(*buffers[i], Bytes(100'000, 4));
        expectPixels(*images[i], Bytes(imageBytes(ci.format, ci.extent), 4));
    }
}

TEST(Upload, PartsLieBetweenTwoFrames) {
    auto& gpu = Gpu::i();
    const BufferCI ci{.name = "Buffer", .size = 8};
    const auto buffer = unwrap(gpu.create(ci));
    const auto seen = unwrap(gpu.create(ci));

    Brake brake;  // The card begins when it has everything, so no barrier can be missing without a message.
    const auto stop = brake.wait();
    runFrame([&](GpuFrame& frame) { frame.cmd().fillBuffer(buffer->vk(), 0, ci.size, 0x01010101); }, {&stop, 1});
    const auto part = unwrap(gpu.upload(*buffer, 4, Bytes(4, 2)));
    waitForSubmits();
    runFrame([&](GpuFrame& frame) {
        EXPECT_FALSE(gpu.ready(part));
        copy(frame.cmd(), buffer->vk(), 0, seen->vk(), 0, ci.size);
    });
    brake.release();
    expectBytes(*seen, Bytes{1, 1, 1, 1, 2, 2, 2, 2});
    runFrame([&](GpuFrame&) { EXPECT_TRUE(gpu.ready(part)); });
}

TEST(Upload, FramesNeverSeeHalfOfAPart) {
    constexpr u64 SIZE = 3'000'000;
    auto& gpu = Gpu::i();
    const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Changing"}, Bytes(SIZE, 0)));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());

    const std::jthread writer([&] {
        for (u8 value = 1; value < 60; ++value) {
            (void)unwrap(gpu.upload(*buffer, 0, Bytes(SIZE, value)));
        }
    });
    u8 last = 0;
    for (u32 i = 0; i < 60; ++i) {
        const auto seen = unwrap(gpu.create(BufferCI{.name = "Seen", .size = SIZE, .readback = true}));
        check(gpu.wait(runFrame([&](GpuFrame& frame) {
            copy(frame.cmd(), buffer->vk(), 0, seen->vk(), 0, SIZE);
            barrier(frame.cmd());
        })));
        const std::span bytes{seen->data(), SIZE};
        EXPECT_TRUE(same(bytes.first(SIZE - 1), bytes.last(SIZE - 1)));  // All of them are the same.
        EXPECT_GE(bytes.front(), last);
        last = bytes.front();
    }
}

TEST(Upload, DestroyedBeforeItArrives) {
    auto& gpu = Gpu::i();
    runFrames();
    const u64 before = gpu.memory().used;
    for (u32 i = 0; i < 200; ++i) {
        const ImageCI ci{.name = "Gone", .format = Fmt::BC4, .extent = {256, 256}};
        const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Gone"}, Bytes(100'000)));
        const auto image = unwrap(gpu.upload(ci, Bytes(imageBytes(ci.format, ci.extent))));
        (void)unwrap(gpu.upload(*buffer, 5, Bytes(1000)));
        if (i % 10 == 0) {
            runFrame([](GpuFrame&) {});
        }
    }
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    runFrames();
    EXPECT_EQ(gpu.memory().used, before);
}

TEST(Upload, AFailedOneIsNeverReady) {
    const WithoutGpu stopped;
    const ServiceScope<Gpu> scope{Gpu::CI{.headless = true, .validation = Validation::REQUIRED}};
    ASSERT_EQ(scope.result(), Result::OK);
    auto& gpu = Gpu::i();
    const OnSubmit no_memory{[](const vk::SubmitInfo2&) { return vk::Result::eErrorOutOfDeviceMemory; }};
    const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Buffer"}, Bytes(100)));
    EXPECT_EQ(gpu.waitUploads(FOREVER).error_or(Result::OK), Result::DEVICE_LOST);
    EXPECT_EQ(gpu.beginFrame(FOREVER), Result::DEVICE_LOST);  // Or a loading screen would wait for ever.
    EXPECT_FALSE(buffer->ready());
}

// Without it the graphics queue may not see what the other one has written. The validation layer says nothing about that.
TEST(Upload, FramesAndReadbacksWaitForTheOtherQueue) {
    auto& gpu = Gpu::i();
    if (gpu.uploadQueue() == QueueId::GRAPHICS) {
        GTEST_SKIP() << "There is only one queue.";
    }
    const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Buffer"}, Bytes(100)));
    const auto point = unwrap(gpu.waitUploads(FOREVER));
    u64 waits_for = 0;
    const OnSubmit watch{[&](const vk::SubmitInfo2& info) {
        waits_for = info.waitSemaphoreInfoCount == 1 ? info.pWaitSemaphoreInfos->value : 0;
        return vk::Result::eSuccess;
    }};
    runFrame([&](GpuFrame&) { EXPECT_TRUE(buffer->ready()); });
    EXPECT_EQ(waits_for, point.value);
    waits_for = 0;
    (void)unwrap(readback(*buffer));
    EXPECT_EQ(waits_for, point.value);
}

TEST(Upload, WaitingForItCanTakeTooLong) {
    auto& gpu = Gpu::i();
    Brake brake;
    const auto stop = brake.wait();
    (void)unwrap(gpu.queue(gpu.uploadQueue()).submit({.wait = {&stop, 1}}));
    const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Behind it"}, Bytes(100, 1)));
    waitForSubmits();
    EXPECT_EQ(gpu.waitUploads(1ms).error_or(Result::OK), Result::TIMEOUT);
    brake.release();
    EXPECT_TRUE(gpu.waitUploads(FOREVER).has_value());
}

TEST(Upload, RefusesWhatDoesNotFit) {
    auto& gpu = Gpu::i();
    const auto refused = [](const auto& result) { return !result.has_value() && result.error() == Result::INVALID_ARGUMENT; };
    EXPECT_TRUE(refused(gpu.upload(BufferCI{.name = "Nothing"}, {})));
    EXPECT_TRUE(refused(gpu.upload(BufferCI{.name = "Too much", .size = 10}, Bytes(11))));
    const ImageCI ci{.name = "Image", .format = Fmt::BC7, .extent = {12, 10}, .mips = 2, .layers = 2};
    EXPECT_TRUE(refused(gpu.upload(ci, Bytes(imageBytes(ci.format, ci.extent, ci.mips, ci.layers) + 1))));
    EXPECT_TRUE(refused(gpu.upload(ci, Bytes(imageBytes(ci.format, ci.extent, 1, ci.layers)))));

    // The data of an image can be more than a buffer can have.
    const u64 max_size = std::exchange(gpu.card_.props13.maxBufferSize, 100'000);
    EXPECT_TRUE(refused(gpu.upload(ImageCI{.name = "Large", .format = Fmt::R8, .extent = {1000, 100}}, Bytes(100'000))));
    EXPECT_FALSE(refused(gpu.upload(ImageCI{.name = "Good", .format = Fmt::R8, .extent = {1000, 90}}, Bytes(90'000))));
    gpu.card_.props13.maxBufferSize = max_size;

    const auto bytes = toBytes(testBytes(1, 100));
    const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Buffer"}, bytes));
    EXPECT_TRUE(refused(gpu.upload(*buffer, 0, {})));
    EXPECT_TRUE(refused(gpu.upload(*buffer, 0, Bytes(101))));
    EXPECT_TRUE(refused(gpu.upload(*buffer, 100, Bytes(1))));
    EXPECT_TRUE(refused(gpu.upload(*buffer, max<u64>(), Bytes(2))));
    expectBytes(*buffer, bytes);

    const auto pixels = testPixels(1, ci);
    const auto image = unwrap(gpu.upload(ci, pixels));
    const std::vector<ImagePart> wrong = {
        {.extent = {}},                        // Nothing
        {.mip = 2, .extent = {4, 4}},          // No such mip
        {.layer = 2, .extent = {4, 4}},        // No such layer
        {.offset = {2, 0}, .extent = {4, 4}},  // Begins inside of a block
        {.extent = {6, 4}},                    // Ends inside of a block
        {.offset = {8, 0}, .extent = {8, 4}},  // Over the edge
        {.offset = {max<u32>(), 0}, .extent = {4, 4}},
        {.mip = 1, .extent = {12, 4}},  // Fits into mip 0
    };
    for (const auto& part : wrong) {
        const Bytes blocks(imageBytes(ci.format, part.extent));
        EXPECT_TRUE(refused(gpu.upload(*image, part, blocks))) << fmt::format("{} {} in mip {}", part.offset, part.extent, part.mip);
    }
    EXPECT_TRUE(refused(gpu.upload(*image, {.extent = {4, 4}}, Bytes(17))));
    expectPixels(*image, pixels);
}
