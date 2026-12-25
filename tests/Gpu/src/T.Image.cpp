#include <array>
#include <latch>
#include <thread>
#include <vector>

#include "GpuTest.h"
#include "mle/gpu/Readback.h"

TEST(Image, RefusesWhatCannotBe) {
    const u32 max_size = Gpu::i().card().props.limits.maxImageDimension2D;
    const std::vector<ImageCI> wrong = {
        {.name = "NoFormat", .extent = {4, 4}},
        {.name = "NoPixels", .format = Fmt::R8, .extent = {4, 0}},
        {.name = "TooLarge", .format = Fmt::R8, .extent = {max_size + 1, 1}},
        {.name = "NoMip", .format = Fmt::R8, .extent = {4, 4}, .mips = 0},
        {.name = "TooManyMips", .format = Fmt::R8, .extent = {4, 4}, .mips = 4},
        {.name = "NoLayer", .format = Fmt::R8, .extent = {4, 4}, .layers = 0},
        {.name = "TooManyLayers", .format = Fmt::R8, .extent = {4, 4}, .layers = max<u32>()},
        {.name = "CubeOfFive", .format = Fmt::R8, .extent = {4, 4}, .layers = 5, .cube = true},
        {.name = "LongCube", .format = Fmt::R8, .extent = {4, 8}, .layers = 6, .cube = true},
        {.name = "DrawIntoBlocks", .format = Fmt::BC7, .extent = {4, 4}, .use = ImageUseFlagBits::TARGET},
        {.name = "WriteBlocks", .format = Fmt::BC7, .extent = {4, 4}, .use = ImageUseFlagBits::STORAGE},
    };
    for (const auto& ci : wrong) {
        const auto image_r = Gpu::i().create(ci);
        EXPECT_FALSE(image_r.has_value()) << ci.name;
        EXPECT_EQ(image_r.error_or(Result::OK), Result::INVALID_ARGUMENT) << ci.name;
    }
}

// Format.h promises this for every card the engine runs on.
TEST(Image, FormatsCanDoWhatTheyShould) {
    for (usize i = 1; i < FMT_COUNT; ++i) {
        const auto format = as<Fmt>(i);
        const auto& info = fmtInfo(format);
        const bool plain = info.block_size == 1;
        const bool written = plain && !info.srgb && format != Fmt::BGRA8 && format != Fmt::D32F;
        ImageCI ci{.name = "Image", .format = format, .extent = {8, 8}, .use = plain ? ImageUseFlagBits::TARGET : ImageUseFlags{}};
        ci.use.set(ImageUseFlagBits::STORAGE, written);
        EXPECT_TRUE(Gpu::i().create(ci).has_value()) << enumName(format);
    }
}

TEST(Image, ViewsAreMadeOnce) {
    const auto image = unwrap(Gpu::i().create(ImageCI{.name = "Cube", .format = Fmt::RGBA8, .extent = {8, 8}, .mips = 4, .layers = 6, .cube = true}));
    const auto whole = image->view();
    const auto mip = image->view({.mip = 1, .mips = 1});
    const auto side = image->view({.mip = 1, .mips = 1, .layer = 2, .layers = 1});
    EXPECT_NE(whole, mip);
    EXPECT_NE(mip, side);
    EXPECT_EQ(image->view({.mips = 4, .layers = 6}), whole);
    EXPECT_EQ(image->view({.mip = 1, .mips = 1, .layer = 2, .layers = 1}), side);
    EXPECT_EQ(image->view({.mip = 3}), image->view({.mip = 3, .mips = 1}));
}

TEST(Image, ThreadsGetTheSameViews) {
    constexpr usize THREADS = 4;
    for (u32 i = 0; i < 20; ++i) {
        const auto image = unwrap(Gpu::i().create(ImageCI{.name = "Image", .format = Fmt::RGBA8, .extent = {128, 128}, .mips = 8, .layers = 8}));
        std::array<std::vector<vk::ImageView>, THREADS> views;
        std::latch start{THREADS};
        {
            std::array<std::jthread, THREADS> threads;
            for (usize thread = 0; thread < THREADS; ++thread) {
                threads.at(thread) = std::jthread([&, thread] {
                    start.arrive_and_wait();
                    for (u32 part = 0; part < 64; ++part) {
                        views.at(thread).push_back(image->view({.mip = part % 8, .mips = 1, .layer = part / 8, .layers = 1}));
                    }
                });
            }
        }
        for (const auto& mine : views) {
            EXPECT_EQ(mine, views.front());
        }
    }
}

TEST(Image, WrappedOnesStayWhereTheyAre) {
    auto& gpu = Gpu::i();
    const ImageCI ci{.name = "Picture of a window", .format = Fmt::BGRA8, .extent = {4, 4}, .use = ImageUseFlagBits::TARGET};
    const auto owner = unwrap(gpu.create(ci));
    auto wrapped = gpu.wrap(ci, owner->vk());
    runFrame([&](GpuFrame& frame) {
        clear(frame.cmd(), *wrapped);
        wrapped.reset();
    });
    runFrames();
    EXPECT_TRUE(same(unwrap(readback(*owner, 0, 0, vk::ImageLayout::eColorAttachmentOptimal)), Bytes(64, 0)));
}

TEST(Buffer, RefusesImpossibleSizes) {
    EXPECT_EQ(Gpu::i().create(BufferCI{.name = "Empty"}).error_or(Result::OK), Result::INVALID_ARGUMENT);
    EXPECT_EQ(Gpu::i().create(BufferCI{.name = "Endless", .size = max<u64>()}).error_or(Result::OK), Result::INVALID_ARGUMENT);
}
